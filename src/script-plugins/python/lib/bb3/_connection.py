#
# EEZ BB3+ Python package (bb3)
#
# MIT License
# Copyright 2026 Envox d.o.o.
# Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the “Software”), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:
# The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.
# THE SOFTWARE IS PROVIDED “AS IS”, WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.
#

# The connection of the script to BB3+: the pipe of the Python plugin
# (_pipe.py) when BB3+ runs the script, otherwise the SCPI port (_tcp.py).
#
# A connection has:
#   scpi(message) -> (error, error text or None, response text)
#   sleep(seconds), run(), log(message, severity)

_current = None


def set_pipe(connection):
    global _current
    _current = connection


def is_pipe():
    from . import _pipe

    return isinstance(_current, _pipe.PipeConnection)


def connect_tcp(address):
    """Connects to the SCPI port; does nothing in a script BB3+ runs."""
    global _current
    if is_pipe():
        return
    from . import _tcp

    if _current is not None:
        _current.close()
    _current = _tcp.TcpConnection(address)


def get():
    if _current is None:
        connect_tcp(None)
    return _current
