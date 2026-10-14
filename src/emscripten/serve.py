#!/usr/bin/env python3
"""Serves the BB3+ web simulator (build/web) for local use:

    python3 serve.py [port] [folder]

and then open http://localhost:8080/ (the default port).

The threads of BB3+ need SharedArrayBuffer, which the browsers give only to a
page served with these two headers (a "cross-origin isolated" page). Any web
server that sends them can serve the folder.
"""

import functools
import http.server
import os
import sys


class Handler(http.server.SimpleHTTPRequestHandler):
    extensions_map = {
        **http.server.SimpleHTTPRequestHandler.extensions_map,
        ".wasm": "application/wasm",
        ".js": "text/javascript",
    }

    def end_headers(self):
        self.send_header("Cross-Origin-Opener-Policy", "same-origin")
        self.send_header("Cross-Origin-Embedder-Policy", "require-corp")
        # always the last build
        self.send_header("Cache-Control", "no-cache")
        super().end_headers()


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8080
    folder = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(os.path.abspath(__file__)), "build", "web")

    if not os.path.isfile(os.path.join(folder, "bb3-plus.wasm")):
        sys.exit("The web simulator is not built: there is no bb3-plus.wasm in " + folder)

    handler = functools.partial(Handler, directory=folder)
    with http.server.ThreadingHTTPServer(("127.0.0.1", port), handler) as server:
        print("BB3+ web simulator: http://localhost:%d/" % port)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
