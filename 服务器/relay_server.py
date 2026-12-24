# -*- coding: utf-8 -*-
"""
乒乓对决 · 中继服务器（TCP，多人房间版）
--------------------------------------------------------------------------
一个房间最多 6 个座位（slot 0~5，进入球馆后自由走动选球台配对）：
    slot 0 固定是房主（建房的那位），房主一断，整个房间解散
    slot 1 给客机，人走了座位就空出来，后面的人可以补上

服务器只干三件事：
    1) 管房间：开房、分配座位、记录谁在
    2) 搬字节：把某个人发的 DATA 转发给房间里其他所有人（并在前面
       贴 1 字节「这条是谁发的」），游戏层靠这个字节认人
    3) 报进出：谁进来了、谁走了、房主是不是把房关了

谁是场上打球的、谁坐椅子，服务器完全不管 —— 那是房主（游戏主机）裁决的，
通过游戏报文自己广播，服务器只是当个哑巴管道。

一帧的线上格式：
    [4 字节小端长度][1 字节类型][负载...]

客户端 → 服务器：
    1  CREATE + 1 字节 BO + 1 字节模式   建房间（BO：整场打几局 1/3/5/7；模式：0 经典 / 1 道具）
    2  JOIN   + 6 字节房间号   进房间
    3  DATA   + 报文           转发给房间里其他人
    4  LEAVE                   我走了
    5  LIST                    看看现在开着哪些房（不占座位，看完就能断）

服务器 → 客户端：
    11 CREATED     + 6 字节房间号        （房主建房成功，座位固定 0）
    12 JOINED      + 1 字节我的座位号
    13 FULL        房间 6 个座位都满了
    14 NOROOM      没有这个房间号
    15 PEER_JOINED + 1 字节座位号        有人进来了
    16 PEER_LEFT   + 1 字节座位号        有人走了（房间还在，别断线）
    17 ERROR       + 一句人话
    18 PONG        保活应答（客户端发的是空 DATA）
    19 ROOM_CLOSED 房主把房间关了（或者房主掉线了）
    20 ROOM_INFO   + 1 字节 BO + 1 字节人数 + 每人 1 字节座位号
                   刚进房时发一份「现在房里都有谁」，新人不用等别人再进一次
    21 LIST        + 1 字节房间数 + 每房 9 字节（6 房间号 + BO + 人数 + 模式）
                   回给「想看看有哪些房」的人，一次最多 20 个

DATA 转发出去的格式是：[1 字节发送者座位号] + 原始报文

跑法：
    python relay_server.py            # 默认监听 45679
    python relay_server.py 50000      # 换端口
然后用 cpolar / 樱花frp 把这个端口暴露到公网。
"""
import random
import socket
import struct
import sys
import threading
import time

MAX_MEMBERS = 6             # 球馆房间：最多 6 人，先到的人可先选球台配对开打

C_CREATE, C_JOIN, C_DATA, C_LEAVE, C_LIST = 1, 2, 3, 4, 5
S_CREATED, S_JOINED, S_FULL, S_NOROOM = 11, 12, 13, 14
S_PEER_JOINED, S_PEER_LEFT, S_ERROR, S_PONG = 15, 16, 17, 18
S_ROOM_CLOSED, S_ROOM_INFO, S_LIST = 19, 20, 21

# 去掉 0/O/1/I，避免口头报房间号时听错、看错
ALPHABET = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ"

# code -> {
#     "members": [conn0, conn1, None, None]（只用前 2 个座位，其余占位）
#     "host":   房主的 conn（等于 members[0]，单独存一份好判断）
#     "bo":     整场打几局（1/3/5/7），建房时定的，房主开局时用它
#     "born":   建立时刻
# }
rooms = {}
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


def slot_of(room, conn):
    """这个连接坐在几号位；不在房里返回 -1"""
    for i, c in enumerate(room["members"]):
        if c is conn:
            return i
    return -1


def member_slots(room):
    """现在房里有人坐的座位号，升序"""
    return [i for i, c in enumerate(room["members"]) if c is not None]


def room_info_payload(room):
    """[BO][人数][座位号...]，给刚进来的人看「现在房里都有谁」"""
    slots = member_slots(room)
    return bytes([room["bo"], len(slots)] + slots)


def list_payload(limit=20):
    """[房间数][6 字节房间号 + BO + 人数 + 模式]...，给「看看有哪些房」的人"""
    out = bytearray()
    rows = []
    with rooms_lock:
        for code, room in rooms.items():
            rows.append((code, room["bo"], len(member_slots(room)), room.get("item", 0)))
    rows.sort(key=lambda r: (-r[2], r[0]))        # 人多的排前面，一眼看到能进的房
    rows = rows[:limit]
    out.append(len(rows))
    for code, bo, cnt, item in rows:
        out += code.encode("ascii")
        out += bytes([bo, cnt, item])
    return bytes(out)


def broadcast(code, sender_conn, sender_slot, payload):
    """
    把一条 DATA 发给房里除了发送者之外的所有人
    参数：
        code        —— str，房间号
        sender_conn —— socket，谁发的（不给他自己回一份）
        sender_slot —— int，发送者的座位号，会贴在报文最前面
        payload     —— bytes，原始报文
    说明：贴座位号是为了让接收方知道这条是 0 号主机发来的快照，
          还是 2 号客机发来的按键 —— 少了它，多人房里根本分不清谁是谁。
    """
    with rooms_lock:
        room = rooms.get(code)
        if room is None:
            return
        targets = [c for c in room["members"] if c is not None and c is not sender_conn]
    for c in targets:
        send(c, C_DATA, bytes([sender_slot]) + payload)


def close_room(code, why):
    """
    解散房间：通知房里其他人，然后全部断开
    参数：
        code —— str，房间号
        why  —— str，写进日志的原因
    """
    with rooms_lock:
        room = rooms.pop(code, None)
    if room is None:
        return
    others = [c for c in room["members"] if c is not None]
    for c in others:
        send(c, S_ROOM_CLOSED)
        try:
            c.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        try:
            c.close()
        except OSError:
            pass
    print(f"[房间 {code}] 已解散（{why}）")


def leave_room(code, conn):
    """
    一个人离开（不是房主）：空出座位，通知房里其他人，房间继续存在
    参数：
        code —— str，房间号
        conn —— socket，走的人
    """
    with rooms_lock:
        room = rooms.get(code)
        if room is None:
            return -1
        slot = slot_of(room, conn)
        if slot < 0:
            return -1
        room["members"][slot] = None
        targets = [c for c in room["members"] if c is not None]
    for c in targets:
        send(c, S_PEER_LEFT, bytes([slot]))
    print(f"[房间 {code}] {slot} 号位离开，还剩 {len(targets)} 人")
    return slot


def handle(conn, addr):
    print(f"[连接] {addr}")
    code = None
    try:
        while True:
            fr = read_frame(conn)
            if fr is None:
                break
            t, payload = fr

            # ---- 建房 ----
            if t == C_CREATE:
                bo = payload[0] if len(payload) >= 1 else 3
                if bo not in (1, 3, 5, 7):
                    bo = 3
                item = payload[1] if len(payload) >= 2 else 0     # 0 经典 / 1 道具
                if item not in (0, 1):
                    item = 0
                c = new_code()
                if c is None:
                    send(conn, S_ERROR, "服务器房间号用完了".encode("utf-8"))
                    break
                with rooms_lock:
                    rooms[c] = {
                        "members": [conn, None, None, None],   # 房主固定 0 号位
                        "host": conn,
                        "bo": bo,
                        "item": item,
                        "born": time.time(),
                    }
                code = c
                send(conn, S_CREATED, c.encode("ascii"))
                print(f"[建房间] {c}  by {addr}  赛制 BO{bo}  {'道具' if item else '经典'}")

            # ---- 列房间（不占座位，查完就走）----
            elif t == C_LIST:
                send(conn, S_LIST, list_payload())
                print(f"[列房间] {addr}")

            # ---- 进房 ----
            elif t == C_JOIN:
                if len(payload) < 6:
                    send(conn, S_ERROR, "房间号长度不对".encode("utf-8"))
                    break
                c = payload[:6].decode("ascii", "ignore").upper()
                slot = -1
                info = None
                with rooms_lock:
                    room = rooms.get(c)
                    if room is None:
                        send(conn, S_NOROOM)
                        continue
                    if conn in room["members"]:
                        continue                      # 已经在房里了，重复的 JOIN 直接忽略
                    for i in range(MAX_MEMBERS):
                        if room["members"][i] is None:
                            room["members"][i] = conn
                            slot = i
                            break
                    if slot < 0:
                        send(conn, S_FULL)
                        continue
                    info = room_info_payload(room)
                code = c
                send(conn, S_JOINED, bytes([slot]))
                send(conn, S_ROOM_INFO, info)         # 先把房里现有的人告诉新人
                with rooms_lock:
                    room = rooms.get(c)
                    targets = [x for x in room["members"] if x is not None and x is not conn] if room else []
                for x in targets:
                    send(x, S_PEER_JOINED, bytes([slot]))   # 再通知老人：有人来了
                print(f"[进房间] {c}  {slot} 号位  by {addr}")

            # ---- 转发 ----
            elif t == C_DATA:
                if code is None:
                    continue
                # 心跳探针：负载以 PING 开头时，原样回一个 PONG（带着客户端的时间戳），
                # 客户端拿往返时间算 RTT，右上角信号格就是它画的。不转发，别占别人带宽。
                if len(payload) >= 4 and payload[:4] == b"PING":
                    send(conn, S_PONG, payload)
                    continue
                # 兼容老版本的空保活包
                if len(payload) == 0:
                    send(conn, S_PONG)
                    continue
                with rooms_lock:
                    room = rooms.get(code)
                    slot = slot_of(room, conn) if room else -1
                if slot >= 0:
                    broadcast(code, conn, slot, payload)

            # ---- 主动离开 ----
            elif t == C_LEAVE:
                break
    except OSError as e:
        print(f"[异常] {addr}: {e}")
    finally:
        if code:
            with rooms_lock:
                room = rooms.get(code)
                is_host = (room is not None and room["host"] is conn)
            if is_host:
                close_room(code, "房主退出")
            else:
                leave_room(code, conn)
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
    srv.listen(32)
    print("=" * 60)
    print(f"乒乓对决 中继服务器已启动，监听 TCP {port}（每房最多 {MAX_MEMBERS} 人）")
    ips = local_ips()
    if ips:
        print("本机可以做「服务器地址」填进游戏的有：")
        for ip in ips:
            print(f"    {ip}:{port}")
    print("同一局域网：对面直接填上面这个地址")
    print("异地互连：用隧道工具（cpolar / 樱花frp）把这个端口暴露到公网")
    print("按 Ctrl+C 停止服务器")
    print("=" * 60)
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