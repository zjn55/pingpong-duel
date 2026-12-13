# -*- coding: utf-8 -*-
"""
中继服务器自测（不启动游戏，纯协议层）
--------------------------------------------------------------------------
它验证四件事，任何一条不成立游戏就连不上：
  1. 房主 CREATE 之后能拿到 6 位房间号
  2. 客机用这个码 JOIN 能成功，房主收到「对面进来了」
  3. DATA 双向转发，字节一模一样
  4. 房间号错了回 NOROOM；客机断开后房主收到 PEER_LEFT

跑法：python test_relay.py
"""
import socket
import struct
import subprocess
import sys
import time
import os

HERE = os.path.dirname(os.path.abspath(__file__))
PORT = 45679

C_CREATE, C_JOIN, C_DATA, C_LEAVE = 1, 2, 3, 4
S_CREATED, S_JOINED, S_FULL, S_NOROOM = 11, 12, 13, 14
S_PEER_JOINED, S_PEER_LEFT, S_ERROR = 15, 16, 17


def pack(t, payload=b""):
    body = bytes([t]) + payload
    return struct.pack("<I", len(body)) + body


def recv_frame(sock, timeout=3.0):
    sock.settimeout(timeout)
    head = b""
    while len(head) < 4:
        b = sock.recv(4 - len(head))
        if not b:
            return None, None
        head += b
    n = struct.unpack("<I", head)[0]
    body = b""
    while len(body) < n:
        b = sock.recv(n - len(body))
        if not b:
            return None, None
        body += b
    return body[0], body[1:]


def connect():
    s = socket.create_connection(("127.0.0.1", PORT), timeout=3.0)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    return s


def expect(sock, want, tag):
    t, p = recv_frame(sock)
    if t != want:
        print(f"  [失败] {tag}: 期待类型 {want}，收到 {t}（负载 {p!r}）")
        sys.exit(1)
    return p


def main():
    print("[1] 启动服务器 …")
    srv = subprocess.Popen([sys.executable, os.path.join(HERE, "relay_server.py"), str(PORT)],
                           cwd=HERE, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    time.sleep(1.2)
    if srv.poll() is not None:
        print("  [失败] 服务器没起来：", srv.stdout.read().decode("utf-8", "replace"))
        sys.exit(1)

    try:
        print("[2] 房主建房 …")
        host = connect()
        host.sendall(pack(C_CREATE))
        code = expect(host, S_CREATED, "CREATED").decode()
        print(f"  房间号 = {code}（长度 {len(code)}）")
        assert len(code) == 6, "房间号不是 6 位"

        print("[3] 错误房间号 …")
        bad = connect()
        bad.sendall(pack(C_JOIN, b"ZZZZZZ"))
        expect(bad, S_NOROOM, "NOROOM")
        bad.close()
        print("  回 NOROOM 正常")

        print("[4] 客机进房 …")
        cli = connect()
        cli.sendall(pack(C_JOIN, code.encode()))
        side = expect(cli, S_JOINED, "JOINED")
        expect(host, S_PEER_JOINED, "PEER_JOINED")
        print(f"  客机位置 = {side[0]}")

        print("[5] 双向转发 …")
        payload = bytes(range(64))
        cli.sendall(pack(C_DATA, payload))
        got = expect(host, C_DATA, "DATA 客→主")
        assert got == payload, f"字节不一致：{got!r}"
        host.sendall(pack(C_DATA, b"pong" * 20))
        got = expect(cli, C_DATA, "DATA 主→客")
        assert got == b"pong" * 20
        print("  双向字节一致")

        print("[6] 客机断开 …")
        cli.close()
        expect(host, S_PEER_LEFT, "PEER_LEFT")
        print("  房主收到 PEER_LEFT")

        host.close()
        print("\n全部通过 ✅")
    finally:
        srv.terminate()
        try:
            srv.wait(timeout=3)
        except subprocess.TimeoutExpired:
            srv.kill()


if __name__ == "__main__":
    main()