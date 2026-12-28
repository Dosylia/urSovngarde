"""The game's menu page (CEF), read and driven over its debugging port at 127.0.0.1:8384, as the rig tests do.

    page = DevTools()
    page.evaluate("document.title")

Used by live-check.py ("DO page", "CHECK page") and live-launcher-join.py.
On the rig the page is hidden (no dashboard shown), so its animations never advance: a closed popup stays in the page with
`ng-animating`, marked `__ng_removed` on its `app-popup`. Query only what is not inside such a popup.
"""
import base64
import json
import os
import socket
import struct
import urllib.request


class DevTools:
    """Just enough of a WebSocket client for Runtime.evaluate on the page."""

    def __init__(self):
        with urllib.request.urlopen('http://127.0.0.1:8384/json', timeout=5) as answer:
            pages = json.load(answer)
        url = next(p['webSocketDebuggerUrl'] for p in pages if p.get('type') == 'page')
        address, path = url[len('ws://'):].split('/', 1)
        host, port = address.split(':')
        self.sock = socket.create_connection((host, int(port)), timeout=10)
        key = base64.b64encode(os.urandom(16)).decode()
        self.sock.sendall(
            f'GET /{path} HTTP/1.1\r\nHost: {address}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
            f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n'.encode())
        reply = b''
        while b'\r\n\r\n' not in reply:
            chunk = self.sock.recv(4096)
            if not chunk:
                raise ConnectionError('the page closed the debugging connection')
            reply += chunk
        if b' 101 ' not in reply.split(b'\r\n', 1)[0]:
            raise ConnectionError('the page refused the debugging connection')
        self.buffer = reply.split(b'\r\n\r\n', 1)[1]
        self.last_id = 0

    def _send(self, text):
        data = text.encode()
        header = bytearray([0x81])
        if len(data) < 126:
            header.append(0x80 | len(data))
        elif len(data) < 65536:
            header.append(0x80 | 126)
            header += struct.pack('>H', len(data))
        else:
            header.append(0x80 | 127)
            header += struct.pack('>Q', len(data))
        mask = os.urandom(4)
        self.sock.sendall(bytes(header) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(data)))

    def _read(self, count):
        while len(self.buffer) < count:
            chunk = self.sock.recv(65536)
            if not chunk:
                raise ConnectionError('the page closed the debugging connection')
            self.buffer += chunk
        data, self.buffer = self.buffer[:count], self.buffer[count:]
        return data

    def _receive(self):
        message = b''
        while True:
            first, second = self._read(2)
            size = second & 0x7F
            if size == 126:
                size = struct.unpack('>H', self._read(2))[0]
            elif size == 127:
                size = struct.unpack('>Q', self._read(8))[0]
            payload = self._read(size)
            opcode = first & 0x0F
            if opcode == 8:
                raise ConnectionError('the page closed the debugging connection')
            if opcode in (9, 10):
                continue
            message += payload
            if first & 0x80:
                return message.decode()

    def evaluate(self, expression):
        """Run JavaScript in the page and give back its value; an exception in the page raises RuntimeError."""
        self.last_id += 1
        self._send(json.dumps({'id': self.last_id, 'method': 'Runtime.evaluate', 'params': {'expression': expression, 'returnByValue': True}}))
        while True:
            reply = json.loads(self._receive())
            if reply.get('id') == self.last_id:
                result = reply.get('result', {})
                if 'exceptionDetails' in result:
                    raise RuntimeError(result['exceptionDetails'].get('text', 'the page threw'))
                return result.get('result', {}).get('value')
