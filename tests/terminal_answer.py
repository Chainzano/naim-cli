'''Check the CLI's raw HTTP answer in a terminal and a pipe.'''

from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
import subprocess
import sys
import tempfile
import threading

if os.name != "nt":
    import pty
    import tty

PATH = "/api/v1/planes"
TIMEOUT = 8
TEXT = "Answer:\t\u041f\u0440\u0438\u0432\u0456\u0442 \U0001f33f\n".encode("utf-8")
BODY = TEXT + b"NUL=\x00; SOH=\x01; CR=\r; US=\x1f; DEL=\x7f; C1=\xc2\x85; ESC=\x1b; invalid=\x85\n"
TERMINAL_BODY = TEXT + b"NUL= ; SOH= ; CR= ; US= ; DEL= ; C1= ; ESC= ; invalid= \n"


class AnswerHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path != PATH:
            self.send_error(404)
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/plain; charset=utf-8")
        self.send_header("Content-Length", str(len(BODY)))
        self.end_headers()
        self.wfile.write(BODY)

    def log_message(self, _format, *_args):
        pass


def terminal_answer(command, environment):
    master, slave = pty.openpty()
    with (os.fdopen(master, "rb", buffering=0) as reader,
          os.fdopen(slave, "wb", buffering=0) as terminal):
        tty.setraw(slave)
        # The small fixture fits in the terminal queue. Keep the slave open
        # while draining the queue so that Linux does not report EIO at EOF.
        subprocess.run(command, env=environment, stdin=subprocess.DEVNULL,
                       stdout=terminal, check=True, timeout=TIMEOUT)
        os.set_blocking(master, False)
        result = bytearray()
        while block := reader.read(4096):
            result.extend(block)
        return bytes(result)


def check(program):
    with (tempfile.TemporaryDirectory(prefix="naim-terminal-answer-") as home,
          ThreadingHTTPServer(("127.0.0.1", 0), AnswerHandler) as server):
        environment = {"HOME": home, "XDG_CONFIG_HOME": home,
                       "PATH": os.environ.get("PATH", os.defpath), "NO_PROXY": "127.0.0.1"}
        port = server.server_address[1]
        command = [program, "--controller", f"http://127.0.0.1:{port}", "--timeout", "4",
                   "api", "GET", PATH]
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        try:
            if os.name == "nt":
                environment["SystemRoot"] = os.environ["SystemRoot"]
            else:
                terminal = terminal_answer(command, environment)
                assert terminal == TERMINAL_BODY, (terminal, TERMINAL_BODY)

            pipe = subprocess.run(command, env=environment, stdin=subprocess.DEVNULL,
                                  capture_output=True, timeout=TIMEOUT)
            assert pipe.returncode == 0, (pipe.returncode, pipe.stderr)
            assert pipe.stdout == BODY, (pipe.stdout, BODY)
        finally:
            server.shutdown()
            worker.join(timeout=TIMEOUT)


if __name__ == "__main__":
    check(sys.argv[1])
