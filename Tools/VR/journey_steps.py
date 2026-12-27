"""Which step of a long session a failure belongs to.

A script marks each step with a "log -- step: <name>" line.
The driver notes how far the run had come at each, and names the step on whatever fails later in it.
"""

STEP_LINE = '-- step:'
# The places in a step's mark: its name, then how far the run had come in each count.
_NAME, _RESULTS, _INVALID, _CLIENT_LINES = range(4)


class Steps:
    """The steps of one run, each with how many results, invalid reasons and client log lines there were when it began."""

    def __init__(self):
        """Start with no step: a script without any has nothing named."""
        self._marks = []

    def note(self, text, results, invalid, client_lines):
        """
        Take a printed script line as the start of a step, if it is one.

        @param text The line as the bot printed it, without "log ".
        @param results How many results the run has so far.
        @param invalid How many invalid reasons it has so far.
        @param client_lines How many lines the client log holds now.
        """
        if text.startswith(STEP_LINE):
            self._marks.append((text[len(STEP_LINE):].strip(), results, invalid, client_lines))

    def _name_at(self, column, index):
        """
        Find the step in force when the run had come that far.

        @param column Which count of a mark to compare: _RESULTS, _INVALID or _CLIENT_LINES.
        @param index The place of the thing asked about, counted the same way from 0.
        @return The step's name, or an empty text before the first step.
        """
        names = [mark[_NAME] for mark in self._marks if mark[column] <= index]
        return names[-1] if names else ''

    @staticmethod
    def _with_step(text, step):
        """
        Put a step's name on a failure's text.

        @param text What failed.
        @param step The step's name, or an empty text.
        @return The text, naming the step when there is one.
        """
        return '%s [step: %s]' % (text, step) if step else text

    def named_results(self, results):
        """
        Name the step on every failed result.

        @param results The run's (passed, line, detail) results, in the order they were recorded.
        @return The same results, the failed ones with their step on the line.
        """
        return [(ok, line if ok else self._with_step(line, self._name_at(_RESULTS, i)), detail) for i, (ok, line, detail) in enumerate(results)]

    def named_invalid(self, invalid):
        """
        Name the step on every invalid reason.

        @param invalid The run's reasons, in the order they were recorded.
        @return The same reasons, each with its step.
        """
        return [self._with_step(reason, self._name_at(_INVALID, i)) for i, reason in enumerate(invalid)]

    def named_at_line(self, text, client_line):
        """
        Name the step a client log line was written in.

        @param text What that line reported.
        @param client_line The line's place in the client log, counted from 0.
        @return The text with its step.
        """
        return self._with_step(text, self._name_at(_CLIENT_LINES, client_line))
