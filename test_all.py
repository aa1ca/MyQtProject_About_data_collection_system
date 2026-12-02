#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
一体化模拟器：同时模拟三块采集板（TCP 客户端）+ PLC（Modbus TCP 从站）。

三块采集板（与 device1/2/3.cpp 解析逻辑严格匹配）:
  板1/板2: 0x01 + 1字节(忽略) + 8通道×2字节小端uint16 + 0x0A   共19字节
  板3:     0x01 + 1字节(忽略) + 6通道×2字节小端uint16 + 0x0A   共15字节
  物理值换算(软件端): value = raw/65535*20.48 - 10.24

PLC（与 plcworker.h 顶部常量一致，改动需两边同步）:
  功能码 03 读保持寄存器，单元号 1，起始地址 0，数量 25：
    寄存器 0~15 → 碟簧位移 1~16；16~19 → 油压 1~4；20~21 → 速度 1~2；22~23 → 位移 1~2；
    24 → 螺母温度
  换算（软件端）: 物理值 = int16 原始值 × 0.1，故模拟器寄存器存 round(物理值/0.1)

用法:
  1. 软件系统设置页: 三块板 IP 改 127.0.0.1（端口 8081/8083/8082），
     PLC 行 IP 填 127.0.0.1、端口 502，点"一键启动"
  2. 运行全部:  python test_all.py
     只跑板子:  python test_all.py --no-plc
     只跑 PLC:  python test_all.py --no-boards
     常用参数:  python test_all.py --rate 1000 --duration 60 --plc-port 1502
  3. Ctrl+C 停止。注意: 满2000点会真实写入数据库（板子数据）。
"""

import argparse
import math
import socket
import struct
import threading
import time

STOP = threading.Event()
STATS_LOCK = threading.Lock()

BOARD_STATS = {}            # 板名 -> 已发送帧数
PLC_STATS = {"conn": 0, "req": 0}   # PLC 连接数 / 已服务请求数

# ================= 三块采集板模拟（TCP 客户端） =================

def phys_to_raw(value):
    """物理值(-10.24~10.24) -> 16位原始值，与软件 scaledIntToFloat 互逆"""
    v = max(-10.24, min(10.24, value))
    return int((v + 10.24) / 20.48 * 65535) & 0xFFFF

def safe_raw(raw):
    """避开 0x01/0x0A 字节，防止帧头/帧尾误判导致丢帧"""
    r = raw & 0xFFFF
    if (r & 0xFF) in (0x01, 0x0A):
        r = (r & 0xFF00) | ((r & 0xFF) + 2)
    if (r >> 8) in (0x01, 0x0A):
        r = (r & 0x00FF) | (0x20 << 8)
    return r & 0xFFFF

def build_frame(values):
    """按协议打包一帧: 帧头 + 保留字节 + 通道数据 + 帧尾"""
    buf = bytearray(b'\x01\x00')
    for v in values:
        buf += struct.pack('<H', safe_raw(phys_to_raw(v)))
    buf += b'\x0A'
    return bytes(buf)

def sine(offset, amp, freq_hz, phase=0.0):
    return lambda t: offset + amp * math.sin(2 * math.pi * freq_hz * t + phase)

def stamp(base, peak, period, width, ch_no):
    """打击力: 周期性冲击脉冲 + 微小波动"""
    def gen(t):
        ph = t % period
        if ph < width:
            return base + (peak - base) * math.sin(math.pi * ph / width)
        return base + 0.2 * math.sin(2 * math.pi * 3 * t + ch_no)
    return gen

# 板1 -> 端口8081: 通道1~2 滑块速度, 3~4 滑块位移, 5~8 保留
BOARD1 = [sine(5, 3, 1.0), sine(5, 3, 1.5),
          sine(5, 4, 0.5), sine(5, 4, 0.7, 1.0),
          lambda t: 5.0, lambda t: 5.0, lambda t: 5.0, lambda t: 5.0]

# 板2 -> 端口8083: 通道1~4 打击力(不同周期的冲击), 5~8 备用
BOARD2 = [stamp(1, 9, 1.8, 0.15, 0), stamp(1, 9, 2.0, 0.12, 1),
          stamp(1, 9, 2.2, 0.18, 2), stamp(1, 9, 2.5, 0.10, 3),
          lambda t: 5.0, lambda t: 5.0, lambda t: 5.0, lambda t: 5.0]

# 板3 -> 端口8082: 通道1~6 电机振动(不同频率的较高频正弦)
BOARD3 = [sine(5, 2, 15), sine(5, 2, 18), sine(5, 2, 21),
          sine(5, 2, 24), sine(5, 2, 27), sine(5, 2, 30)]

def board_sender(name, host, port, gens, rate, duration):
    """发送线程：连到软件的监听端口，按 rate 连续推流，断线自动重连"""
    period = 1.0 / rate
    while not STOP.is_set():
        try:
            sock = socket.create_connection((host, port), timeout=2)
        except OSError:
            print(f"[{name}] 等待软件启动监听 {host}:{port} ...")
            STOP.wait(2)
            continue

        print(f"[{name}] 已连接 {host}:{port}，开始发送 {len(gens)} 通道数据")
        try:
            i = 0
            next_t = time.monotonic()
            while not STOP.is_set():
                t = i / rate
                frame = build_frame([g(t) for g in gens])
                sock.sendall(frame)
                i += 1
                with STATS_LOCK:
                    BOARD_STATS[name] = i
                if duration and t >= duration:
                    break
                next_t += period
                delay = next_t - time.monotonic()
                if delay > 0:
                    time.sleep(delay)
                else:               # 发送落后了，重新对齐节拍
                    next_t = time.monotonic()
        except OSError as e:
            if not STOP.is_set():
                print(f"[{name}] 连接断开({e})，2秒后重连")
                STOP.wait(2)
        finally:
            sock.close()
        if duration and i / rate >= duration:
            break

# ================= PLC 模拟（Modbus TCP 从站） =================

PLC_START = time.monotonic()

def spring(i, t):
    """碟簧位移 1~16: 16 路不同相位的缓慢正弦"""
    return 4.0 + 3.0 * math.sin(2 * math.pi * 0.2 * t + i * math.pi / 8)

def pressure(i, t):
    """油压 1~4: 周期 2s 的冲击脉冲"""
    period, width = 2.0, 0.2
    ph = (t + i * 0.05) % period
    if ph < width:
        return 1.0 + 8.0 * math.sin(math.pi * ph / width)
    return 1.0 + 0.2 * math.sin(2 * math.pi * 3 * t + i)

def plc_speed(i, t):
    """PLC 采的滑块速度 1~2（与板1 速度区分）"""
    return 5.0 + 3.0 * math.sin(2 * math.pi * 1.2 * t + i * math.pi / 2)

def plc_dis(i, t):
    """PLC 采的滑块位移 1~2"""
    return 5.0 + 4.0 * math.sin(2 * math.pi * 0.6 * t + i * math.pi / 2)

def nut_temp(t):
    """螺母温度: 缓慢上升/下降的正弦（温度变化通常比振动/压力慢得多）"""
    return 45.0 + 8.0 * math.sin(2 * math.pi * 0.02 * t)

def make_registers(t):
    """物理值 -> int16 原始值，顺序: 碟簧1~16 + 油压1~4 + 速度1~2 + 位移1~2"""
    vals = ([spring(i, t) for i in range(16)] +
            [pressure(i, t) for i in range(4)] +
            [plc_speed(i, t) for i in range(2)] +
            [plc_dis(i, t) for i in range(2)] +
            [nut_temp(t)])
    return [int(round(v / 0.1)) & 0xFFFF for v in vals]

def recv_exact(sock, n):
    """收满 n 字节；对端断开返回 None"""
    buf = b""
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            return None
        buf += chunk
    return buf

def plc_handle_client(conn, addr):
    print(f"[PLC] 主站接入 {addr[0]}:{addr[1]}，等待轮询...")
    try:
        while not STOP.is_set():
            head = recv_exact(conn, 7)            # MBAP: 事务号2+协议2+长度2+单元1
            if head is None:
                break
            tid_hi, tid_lo, p_hi, p_lo, l_hi, l_lo, unit = head
            pdu_len = (l_hi << 8 | l_lo) - 1      # 长度字段含单元号
            if pdu_len < 1:
                continue
            pdu = recv_exact(conn, pdu_len)       # 功能码1+数据
            if pdu is None:
                break
            fc = pdu[0]
            if fc == 3 and len(pdu) == 5:         # 读保持寄存器
                qty = pdu[3] << 8 | pdu[4]
                if qty != 25:
                    resp = bytes([fc | 0x80, 0x02])           # ILLEGAL DATA ADDRESS
                else:
                    regs = make_registers(time.monotonic() - PLC_START)
                    resp = bytes([fc, qty * 2]) + b"".join(r.to_bytes(2, "big") for r in regs)
            else:
                resp = bytes([fc | 0x80, 0x01])               # ILLEGAL FUNCTION

            mbap = bytes([tid_hi, tid_lo, p_hi, p_lo,
                          (len(resp) + 1) >> 8, (len(resp) + 1) & 0xFF, unit])
            conn.sendall(mbap + resp)
            with STATS_LOCK:
                PLC_STATS["req"] += 1
    except OSError as e:
        if not STOP.is_set():
            print(f"[PLC] 连接异常({e})")
    finally:
        conn.close()
        print("[PLC] 主站断开，继续等待接入...")

def plc_accept_loop(srv):
    while not STOP.is_set():
        try:
            conn, addr = srv.accept()
        except OSError:
            return
        with STATS_LOCK:
            PLC_STATS["conn"] += 1
        threading.Thread(target=plc_handle_client, args=(conn, addr),
                         daemon=True).start()

# ================= 主程序 =================

def main():
    ap = argparse.ArgumentParser(description="一体化模拟器：三块采集板 + PLC")
    ap.add_argument("--host", default="127.0.0.1",
                    help="软件监听的IP，板子连到这里(默认127.0.0.1)")
    ap.add_argument("--ports", default="8081,8083,8082",
                    help="三块板端口,顺序:板1,板2,板3 (默认 8081,8083,8082)")
    ap.add_argument("--rate", type=int, default=1000, help="板子发送频率Hz(默认1000)")
    ap.add_argument("--duration", type=float, default=0, help="板子持续秒数,0=无限(默认0)")
    ap.add_argument("--plc-host", default="0.0.0.0", help="PLC监听地址(默认0.0.0.0)")
    ap.add_argument("--plc-port", type=int, default=502,
                    help="PLC端口(默认502，Linux非root需换高位)")
    ap.add_argument("--no-boards", action="store_true", help="不跑板子，只跑PLC")
    ap.add_argument("--no-plc", action="store_true", help="不跑PLC，只跑板子")
    args = ap.parse_args()

    threads = []
    boards = []

    # ---- 启动板子发送线程 ----
    if not args.no_boards:
        p1, p2, p3 = (int(x) for x in args.ports.split(","))
        boards = [("板1", p1, BOARD1), ("板2", p2, BOARD2), ("板3", p3, BOARD3)]
        for n, p, g in boards:
            th = threading.Thread(target=board_sender, daemon=True,
                                  args=(n, args.host, p, g, args.rate, args.duration))
            th.start()
            threads.append(th)

    # ---- 启动 PLC 从站 ----
    plc_srv = None
    if not args.no_plc:
        plc_srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        plc_srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        try:
            plc_srv.bind((args.plc_host, args.plc_port))
        except OSError as e:
            print(f"PLC 监听 {args.plc_host}:{args.plc_port} 失败: {e}")
            print("端口被占用时换 --plc-port 1502，并在软件设置页同步改端口")
            plc_srv.close()
            plc_srv = None
        else:
            plc_srv.listen(2)
            threading.Thread(target=plc_accept_loop, args=(plc_srv,),
                             daemon=True).start()
            print(f"PLC 模拟器已启动: {args.plc_host}:{args.plc_port}")

    if boards:
        print(f"板子模拟器: host={args.host} rate={args.rate}Hz "
              f"duration={args.duration or '无限'}")
    print("Ctrl+C 停止\n")

    try:
        last = {}
        while True:
            time.sleep(5)
            with STATS_LOCK:
                bsnap = dict(BOARD_STATS)
                pconn, preq = PLC_STATS["conn"], PLC_STATS["req"]
            if boards:
                line = "  ".join(
                    f"{n}:{bsnap.get(n, 0) - last.get(n, 0):5d}帧/5s 总{bsnap.get(n, 0)}"
                    for n, _, _ in boards)
                print("板: " + line)
            if plc_srv is not None:
                print(f"  PLC: 连接数:{pconn}  累计应答:{preq}")
            last = bsnap

            # 只跑板子且全部结束时退出；带 PLC 则持续到 Ctrl+C
            if plc_srv is None and all(not th.is_alive() for th in threads):
                break
    except KeyboardInterrupt:
        pass
    finally:
        STOP.set()
        if plc_srv is not None:
            plc_srv.close()
        for th in threads:
            th.join(timeout=3)
        print("\n模拟器已停止")

if __name__ == "__main__":
    main()
