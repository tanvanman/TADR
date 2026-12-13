"""The pipe's one client for the game's life, serving it to any number of tadr-cli commands at once.

TADR's pipe takes a single client, so each running instance has one broker, started by `launch`:
it holds the pipe (plat.Backend: tadrpipe.exe under Wine, the pipe itself on Windows) and listens on
a loopback TCP port, both platforms alike. A client's first line is the instance's token, read
from broker.json beside the port, so only someone who can read the instance's folder can drive
its game; then it sends command lines and gets each one's reply line. The pipe answers one line at
a time, so lines from different clients are relayed in the order they arrive, each whole. The
broker ends when the pipe closes or the game's process ends.
"""
import os
import secrets
import selectors
import socket

from .core import PIPE_LINE, Inst, write_json
from . import plat



def serve(name: str) -> int:
    inst = Inst(name)
    # Before the pipe: a launch that gives up while this waits for it must still find this process.
    me = {"pid": os.getpid(), "started": plat.started(os.getpid())}
    write_json(inst.broker_id_path, me)
    try:
        backend = plat.Backend(inst)
    except (ConnectionError, OSError) as e:
        print(e, flush=True)
        return 2
    print("pipe connected", flush=True)
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.bind(("127.0.0.1", 0))
    srv.listen(8)
    token = secrets.token_hex(16)
    # broker.json appears only once the socket accepts, which is what `launch` waits for
    write_json(inst.broker_path, {"port": srv.getsockname()[1], "token": token})
    # serving: `launch` is done, so a later absence of broker.json means this broker is ending
    try:
        write_json(inst.broker_id_path, {**me, "serving": True})
    except OSError:                     # Windows: a reader holds the file; it only shapes messages
        pass
    sel = selectors.DefaultSelector()
    sel.register(srv, selectors.EVENT_READ)
    pending = {}          # a client: the bytes it has sent past its last whole line
    trusted = set()       # clients whose first line was the token

    def drop(conn):
        sel.unregister(conn)
        conn.close()
        pending.pop(conn, None)
        trusted.discard(conn)

    def send(conn, line: str):
        """One reply line to a client; a client that has gone is dropped."""
        try:
            conn.sendall((line + "\n").encode())
        except OSError:
            drop(conn)

    try:
        while backend.alive():               # the pipe and the game's process both
            for key, _ in sel.select(timeout=1.0):
                if key.fileobj is srv:
                    conn, _ = srv.accept()
                    sel.register(conn, selectors.EVENT_READ)
                    pending[conn] = b""
                    continue
                conn = key.fileobj
                try:
                    data = conn.recv(65536)
                except OSError:
                    data = b""
                if not data:
                    drop(conn)
                    continue
                pending[conn] += data
                while conn in pending and b"\n" in pending[conn]:
                    line, pending[conn] = pending[conn].split(b"\n", 1)
                    if conn not in trusted:
                        if secrets.compare_digest(line.strip(), token.encode()):
                            trusted.add(conn)
                        else:
                            drop(conn)
                        continue
                    if len(line) >= PIPE_LINE:
                        send(conn, f"ERR line too long: the pipe reads {PIPE_LINE - 1} bytes a line")
                        continue
                    text = line.decode(errors="replace").strip()
                    if not text:
                        continue
                    reply = backend.ask(text)
                    if reply is None:
                        send(conn, "ERR the game's pipe closed")
                        return 3
                    send(conn, reply)
    finally:
        for conn in list(pending):
            conn.close()
        inst.broker_path.unlink(missing_ok=True)
        srv.close()
        backend.close()
    return 0
