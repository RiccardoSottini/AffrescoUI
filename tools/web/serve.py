#!/usr/bin/env python3
"""Serves the browser site to this computer alone, as a web host would: the compressed copies and the headers of
web/_headers.

    python3 tools/web/serve.py [build-web/site] [--port 8000]
"""
import argparse
import fnmatch
import http.server
import pathlib
import urllib.parse

TYPES = {".html": "text/html; charset=utf-8", ".js": "text/javascript; charset=utf-8", ".css": "text/css; charset=utf-8",
         ".wasm": "application/wasm", ".svg": "image/svg+xml", ".png": "image/png", ".ico": "image/x-icon"}


def read_headers(file):
    """The headers of each path pattern in a _headers file: its line, then a header a line, or "! Name" to take one away."""
    rules = []
    for line in file.read_text(encoding="utf-8").splitlines():
        if line.startswith("/"):
            rules.append((line.strip(), []))
        elif line.startswith("  "):
            rules[-1][1].append(line.strip())
    return rules


class Site(http.server.BaseHTTPRequestHandler):
    """Answers a page's requests from the site's folder."""

    protocol_version = "HTTP/1.1"
    folder = pathlib.Path()  # set by main()
    rules = []  # set by main()

    def do_GET(self):  # noqa: N802 (the name http.server calls)
        """Sends the file asked for, compressed if there is a copy and the browser takes it."""
        name = urllib.parse.unquote(urllib.parse.urlsplit(self.path).path)
        file = (self.folder / (name.lstrip("/") or "index.html")).resolve()
        if not file.is_relative_to(self.folder) or not file.is_file():
            self.send_error(404)
            return
        accepted = {coding.split(";")[0].strip() for coding in self.headers.get("Accept-Encoding", "").split(",")}
        found = next((copy for copy in (("br", ".br"), ("gzip", ".gz"))
                      if copy[0] in accepted and pathlib.Path(f"{file}{copy[1]}").is_file()), ("", ""))
        data = pathlib.Path(f"{file}{found[1]}").read_bytes()
        self.send_response(200)
        for header, value in self.headers_of(name).items():
            self.send_header(header, value)
        self.send_header("Content-Type", TYPES.get(file.suffix, "application/octet-stream"))
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Vary", "Accept-Encoding")
        if found[0]:
            self.send_header("Content-Encoding", found[0])
        self.end_headers()
        if self.command == "GET":
            self.wfile.write(data)

    def handle_one_request(self):
        """Answers one request; a page that was closed meanwhile is nothing to report."""
        try:
            super().handle_one_request()
        except ConnectionError:
            self.close_connection = True

    do_HEAD = do_GET

    def headers_of(self, name):
        """The headers the rules give a path."""
        given = {}
        for pattern, lines in self.rules:
            if fnmatch.fnmatchcase(name, pattern):
                for line in lines:
                    if line.startswith("! "):
                        given.pop(line[2:], None)
                    else:
                        header, value = line.split(": ", 1)
                        given[header] = value
        return given

    def log_message(self, format, *args):  # noqa: A002 (the name http.server calls)
        """Says only what went wrong."""
        if len(args) > 1 and not str(args[1]).startswith(("2", "3")):
            super().log_message(format, *args)


def main():
    """Reads the command line and serves until it is stopped."""
    arguments = argparse.ArgumentParser(description=__doc__.split("\n\n", maxsplit=1)[0])
    arguments.add_argument("site", nargs="?", type=pathlib.Path, default=pathlib.Path("build-web/site"))
    arguments.add_argument("--port", type=int, default=8000)
    options = arguments.parse_args()
    Site.folder = options.site.resolve()
    Site.rules = read_headers(Site.folder / "_headers")
    with http.server.ThreadingHTTPServer(("127.0.0.1", options.port), Site) as server:
        print(f"http://localhost:{server.server_port}/", flush=True)
        try:
            server.serve_forever()
        except KeyboardInterrupt:
            pass


if __name__ == "__main__":
    main()
