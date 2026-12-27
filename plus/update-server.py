#!/usr/bin/env python3
"""Offer an installer to KiCad Plus as if it were a release on GitHub, to try the updater.

  update-server.py <file> <release number> [port]

Then start KiCad Plus with KICAD_PLUS_UPDATE_SERVER=http://127.0.0.1:8099/
"""
import hashlib, json, os, sys
from http.server import BaseHTTPRequestHandler, HTTPServer

path, number = sys.argv[1], int(sys.argv[2])
port = int(sys.argv[3]) if len(sys.argv) > 3 else 8099
data = open(path, "rb").read()
name = os.path.basename(path)
releases = json.dumps([{
    "tag_name": f"v11.0.0-plus{number}", "draft": False,
    "assets": [{"name": name, "size": len(data), "digest": "sha256:" + hashlib.sha256(data).hexdigest(),
                "browser_download_url": f"http://127.0.0.1:{port}/{name}"}]}]).encode()


class Handler(BaseHTTPRequestHandler):
    def do_GET(self):
        body = releases if self.path.startswith("/releases") else data if self.path == "/" + name else None
        self.send_response(200 if body is not None else 404)
        self.send_header("Content-Length", str(len(body or b"")))
        self.end_headers()
        self.wfile.write(body or b"")


HTTPServer(("127.0.0.1", port), Handler).serve_forever()
