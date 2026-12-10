"""Tests for script_tickets.py: the ticket header of a live script and its code hash.

Run: python Tools/VR/test_script_tickets.py
"""
import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import script_tickets  # noqa: E402


class ReadTicketHeader(unittest.TestCase):
    def test_a_script_naming_its_ticket(self):
        self.assertEqual(script_tickets.read_ticket_header('# A test.\n# ticket: T-270\nlog x\n'), (['T-270'], []))

    def test_several_tickets_and_a_known_red(self):
        text = '# ticket: T-270, T-271\n# known red: T-291\n# ticket: T-270 T-272\n'
        self.assertEqual(script_tickets.read_ticket_header(text), (['T-270', 'T-271', 'T-272'], ['T-291']))

    def test_no_header_names_nothing(self):
        self.assertEqual(script_tickets.read_ticket_header('# A test about T-12, mentioned in prose.\nlog x\n'), ([], []))

    def test_a_command_line_is_never_read_as_a_header(self):
        self.assertEqual(script_tickets.read_ticket_header('log ticket: T-5\n'), ([], []))

    def test_case_and_spacing_do_not_matter(self):
        self.assertEqual(script_tickets.read_ticket_header('#Known Red:T-291\r\n'), ([], ['T-291']))


class CodeHash(unittest.TestCase):
    def test_a_new_header_or_comment_keeps_the_hash(self):
        before = b'# A test.\nlog x\nwait 3\n'
        after = b'# A test, reworded.\n# ticket: T-270\n\nlog x\nwait 3\n'
        self.assertEqual(script_tickets.code_hash(before), script_tickets.code_hash(after))

    def test_line_endings_keep_the_hash(self):
        self.assertEqual(script_tickets.code_hash(b'log x\nwait 3\n'), script_tickets.code_hash(b'log x\r\nwait 3\r\n'))

    def test_a_changed_command_changes_the_hash(self):
        self.assertNotEqual(script_tickets.code_hash(b'log x\nwait 3\n'), script_tickets.code_hash(b'log x\nwait 4\n'))


class MergeTickets(unittest.TestCase):
    def test_sources(self):
        self.assertEqual(script_tickets.merge_tickets(['T-1'], []), (['T-1'], 'header'))
        self.assertEqual(script_tickets.merge_tickets([], ['T-2']), (['T-2'], 'flag'))
        self.assertEqual(script_tickets.merge_tickets(['T-1'], ['T-1', 'T-2']), (['T-1', 'T-2'], 'both'))
        self.assertEqual(script_tickets.merge_tickets([], []), ([], None))


if __name__ == '__main__':
    unittest.main()
