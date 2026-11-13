#
# EEZ BB3+ Application
# Copyright (C) 2026-present, Envox d.o.o.
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.
#

# Runs a script for the Python plugin of BB3+ (script-python.cpp), which
# starts it as: python -B -X utf8 runner.py <script>
#
# The script runs as __main__ with its folder as the current folder and the
# first entry of sys.path, like "python <script>". The bb3 package is
# imported from the folder of this file, which isn't left in sys.path.

import os
import sys


def main():
    lib_folder = os.path.normcase(os.path.dirname(os.path.abspath(__file__)))
    sys.path[:] = [entry for entry in sys.path if os.path.normcase(os.path.abspath(entry or os.curdir)) != lib_folder]
    sys.path.insert(0, lib_folder)
    from bb3 import _pipe

    del sys.path[0]

    script = os.path.abspath(sys.argv[1])
    script_folder = os.path.dirname(script)
    sys.argv = [script] + sys.argv[2:]
    sys.path.insert(0, script_folder)
    os.chdir(script_folder)

    sys.exit(_pipe.run_script(script))


main()
