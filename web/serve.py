#!/usr/bin/env python3
"""Optional offline preview: serve only this installer on the local computer."""
import argparse, functools, http.server, threading, webbrowser
from pathlib import Path

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument('--port',type=int,default=8127)
    p.add_argument('--no-browser',action='store_true')
    a=p.parse_args()
    class Handler(http.server.SimpleHTTPRequestHandler):
        extensions_map={**http.server.SimpleHTTPRequestHandler.extensions_map,'.wasm':'application/wasm','.js':'text/javascript'}
        def list_directory(self,path): self.send_error(404);return None
        def do_POST(self): self.send_error(405,'This installer never accepts uploads')
        def end_headers(self):
            self.send_header('X-Content-Type-Options','nosniff')
            self.send_header('Cache-Control','no-store')
            super().end_headers()
    handler=functools.partial(Handler,directory=str(Path(__file__).resolve().parent))
    with http.server.ThreadingHTTPServer(('127.0.0.1',a.port),handler) as server:
        url=f'http://127.0.0.1:{server.server_port}/'
        print('WOTW-NX installer:',url,'\nLocal preview only. Ctrl+C stops the server.',flush=True)
        if not a.no_browser:threading.Timer(.3,lambda:webbrowser.open(url)).start()
        try:server.serve_forever()
        except KeyboardInterrupt:pass
if __name__=='__main__':main()
