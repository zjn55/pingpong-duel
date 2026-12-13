# -*- coding: utf-8 -*-
"""
乒乓对决 · 中继服务器（TCP）
--------------------------------------------------------------------------
为什么是 TCP：ngrok 只转发 TCP，不转发 UDP，所以游戏这边把 UDP 换成了
「TCP + 长度前缀」的传输，报文内容（NetProtocol.h 里的结构）一个字节都没改。

一帧的线上格式：
    [4 字节小端长度][1 字节类型][负载...]

客户端 → 服务器：
    1  CREATE                 建房间
    2  JOIN  + 6 字节房间号   进房间
    3  DATA  + 报文           要转给对面的字节
    4  LEAVE                  我走了

服务器 → 客户端：
    11 CREATED    + 6 字节房间号
    12 JOINED     + 1 字节位置（0 近端 / 1 远端）
    13 FULL      房间满
    14 NOROOM    没有这个房间号
    15 PEER_JOINED  对面进来了
    16 PEER_LEFT    对面走了
    17 ERROR      + 一句人话
    18 PONG       保活应答（客户端发的是空 DATA，没东西可转，就回这个）

跑法：
    python relay_server.py            # 默认监听 45679
    python relay_server.py 50000      # 换端口
然后用 ngrok 把这个端口暴露出去：  ngrok tcp 45679
"""
import random
import socket
import struct
import sys
import threading
import time

C_CREATE, C_JOIN, C_DATA, C_LEAVE = 1, 2, 3, 4
S_CREATED, S_JOINED, S_FULL, S_NOROOM = 11, 12, 13, 14
S_PEER_JOINED, S_PEER_LEFT, S_ERROR = 15, 16, 17
S_PONG = 18

# 去掉 0/O/1/I，避免口头报房间号时听错、看错
ALPHABET = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ"

rooms = {}          # code -> {"host": conn, "client": conn, "born": ts}
rooms_lock = threading.Lock()


def pack(t, payload=b""):
    body = bytes([t]) + payload
    return struct.pack("<I", len(body)) + body


def send(conn, t, payload=b""):
    try:
        conn.sendall(pack(t, payload))
        return True
    except OSError:
        return False


def recv_exact(conn, n):
    buf = b""
    while len(buf) < n:
        chunk = conn.recv(n - len(buf))
        if not chunk:
            return None
        buf += chunk
    return buf


def read_frame(conn):
    """读一帧，超时/断开返回 None"""
    head = recv_exact(conn, 4)
    if head is None:
        return None
    (length,) = struct.unpack("<I", head)
    if length == 0 or length > 65536:
        return None
    body = recv_exact(conn, length)
    if body is None:
        return None
    return body[0], body[1:]


def new_code():
    """随机 6 位房间号，撞了就重来（32^6 足够大，基本一次成功）"""
    for _ in range(200):
        code = "".join(random.choice(ALPHABET) for _ in range(6))
        if code not in rooms:
            return code
    return None


def peer_of(code, conn):
    r = rooms.get(code)
    if not r:
        return None
    if r["host"] is conn:
        return r["client"]
    if r["client"] is conn:
        return r["host"]
    return None


def drop_room(code, who):
    """who 断开：通知另一个人，然后把房间删掉"""
    with rooms_lock:
        r = rooms.pop(code, None)
    if not r:
        return
    other = r["client"] if r["host"] is who else r["host"]
    if other:
        send(other, S_PEER_LEFT)
        try:
            other.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            other.close()
        except OSError:
            pass
    print(f"[房间 {code}] 己关闭")


def handle(conn, addr):
    print(f"[连接] {addr}")
    code = None
    try:
        while True:
            fr = read_frame(conn)
            if fr is None:
                break
            t, payload = fr

            if t == C_CREATE:
                c = new_code()
                if c is None:
                    send(conn, S_ERROR, "服务器房间号用完了".encode("utf-8"))
                    break
                with rooms_lock:
                    rooms[c] = {"host": conn, "client": None, "born": time.time()}
                code = c
                send(conn, S_CREATED, c.encode("ascii"))
                print(f"[建房间] {c}  by {addr}")

            elif t == C_JOIN:
                if len(payload) < 6:
                    send(conn, S_ERROR, "房间号长度不对".encode("utf-8"))
                    break
                c = payload[:6].decode("ascii", "ignore").upper()
                with rooms_lock:
                    r = rooms.get(c)
                    if r is None:
                        send(conn, S_NOROOM)
                        continue
                    if r["client"] is not None:
                        send(conn, S_FULL)
                        continue
                    r["client"] = conn
                    host = r["host"]
                code = c
                send(conn, S_JOINED, bytes([1]))          # 进房间的是 1 号位
                send(host, S_PEER_JOINED)                 # 通知房主：人来了
                print(f"[进房间] {c}  by {addr}")

            elif t == C_DATA:
                if code is None:
                    continue
                # 空负载 = 客户端的保活心跳：没东西可转，回一个 PONG 让对面知道服务器还活着
                if len(payload) == 0:
                    send(conn, S_PONG)
                    continue
                other = peer_of(code, conn)
                if other is not None:
                    send(other, C_DATA, payload)

            elif t == C_LEAVE:
                break
    except OSError as e:
        print(f"[异常] {addr}: {e}")
    finally:
        if code:
            drop_room(code, conn)
        try:
            conn.close()
        except OSError:
            pass
        print(f"[断开] {addr}")


def local_ips():
    """列出本机所有 IPv4，省得房主自己敲 ipconfig 猜该填哪个"""
    out = []
    try:
        for info in socket.getaddrinfo(socket.gethostname(), None, socket.AF_INET):
            ip = info[4][0]
            if ip not in out and not ip.startswith("127."):
                out.append(ip)
    except OSError:
        pass
    return out


def main():
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 45679
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", port))
    srv.listen(16)
    print("=" * 56)
    print(f"乒乓对决 中继服务器已启动，监听 TCP {port}")
    ips = local_ips()
    if ips:
        print("本机可以做「服务器地址」填进游戏的有：")
        for ip in ips:
            print(f"    {ip}:{port}")
    print("同一局域网：对面直接填上面这个地址")
    print("异地互连：先用 ZeroTier/蒲公英这类组网，再填组网分配的地址")
    print("           或者用隧道工具把这个端口暴露到公网（ngrok / cpolar）")
    print("按 Ctrl+C 停止服务器")
    print("=" * 56)
    try:
        while True:
            conn, addr = srv.accept()
            conn.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            threading.Thread(target=handle, args=(conn, addr), daemon=True).start()
    except KeyboardInterrupt:
        print("\n[退出]")
    finally:
        srv.close()


if __name__ == "__main__":
    main()