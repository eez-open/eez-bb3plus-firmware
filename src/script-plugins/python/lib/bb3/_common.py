#
# EEZ BB3+ Python package (bb3)
#
# MIT License
# Copyright 2026 Envox d.o.o.
# Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
# The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
# THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#

# What the connections share: the SCPI error, the conversion of a response.

# the errors of one message read from the error queue, at most
MAX_ERRORS = 32


class ScpiError(Exception):
    """A SCPI command of the script failed.

    code: the SCPI error number, e.g. -113
    text: the error text, e.g. 'Undefined header;FOO:BAR' (None if unknown)
    command: the message the script sent
    """

    def __init__(self, code, text, command):
        self.code = code
        self.text = text
        self.command = command
        if text is None:
            super().__init__(f"{code} ({command})")
        else:
            super().__init__(f'{code},"{text}" ({command})')


def parse_error(response):
    """The (code, text) of a SYSTem:ERRor? response: '-113,"Undefined header"'."""
    code, _, text = response.partition(",")
    try:
        code = int(code)
    except ValueError:
        return None, response
    text = text.strip()
    if len(text) >= 2 and text[0] == '"' and text[-1] == '"':
        text = text[1:-1].replace('""', '"')
    return code, text


def is_query(message):
    """True if the message has a query (a '?' outside the quoted strings)."""
    quote = None
    for c in message:
        if quote:
            if c == quote:
                quote = None
        elif c in "\"'":
            quote = c
        elif c == "?":
            return True
    return False


def convert_response(response):
    """None for no response, an int, a float, a quoted string without its
    quotes, otherwise the response text (e.g. a list: '1.0,2.0')."""
    if response == "":
        return None
    if len(response) >= 2 and response[0] == '"' and response[-1] == '"':
        inner = response[1:-1]
        if '"' not in inner.replace('""', ""):
            return inner.replace('""', '"')
        return response
    # Python reads "1_000" and " 5" as numbers, SCPI doesn't
    if "_" in response or response != response.strip():
        return response
    try:
        return int(response)
    except ValueError:
        pass
    try:
        return float(response)
    except ValueError:
        return response
