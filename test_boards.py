#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
模拟三块采集板（TCP 客户端）向采集软件（TCP 服务器）发送数据。

帧格式（与 device1/2/3.cpp 解析逻辑严格匹配）:
  板1/板2: 0x01 + 1字节(忽略) + 8通道×2字节小端uint16 + 0x0A   共19字节
  板3:     0x01 + 1字节(忽略) + 6通道×2字节小端uint16 + 0x0A   共15字节
  物理值换算(软件端): value = raw/65535*20.48 - 10.24

用法:
  1. 软件系统设置页: 三块板 IP 改成 127.0.0.1（本机测试），
     端口保持 8081 / 8083 / 8082，点"启动监听"
  2. 运行:  python test_boards.py            (默认 127.0.0.1, 1kHz, 无限时长)
     可选:  python test_boards.py --host 192.168.1.182 --rate 1000 --duration 60
  3. Ctrl+C 停止。注意: 满2000点会真实写入数据库。
"""

import argparse
import math
import socket
import struct
import threading
import time

STOP = threading.Event()
STATS = {}          # 板名 -> 已发送帧数
STATS_LOCK = threading.Lock()

# ---------------- 帧构造 ----------------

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

# ---------------- 信号发生器（不同板不同波形，便于在曲线上区分）----------------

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

# 板1 -> 端口8081: 通道1~3 滑块速度(快正弦), 4~6 滑块位移(慢正弦), 7~8 备用
BOARD1 = [sine(5, 3, 1.0), sine(5, 3, 1.5), sine(5, 3, 2.0),
          sine(5, 4, 0.5), sine(5, 4, 0.7, 1.0), sine(5, 4, 0.9, 2.0),
          lambda t: 5.0, lambda t: 5.0]

# 板2 -> 端口8083: 通道1~4 打击力(不同周期的冲击), 5~8 备用
BOARD2 = [stamp(1, 9, 1.8, 0.15, 0), stamp(1, 9, 2.0, 0.12, 1),
          stamp(1, 9, 2.2, 0.18, 2), stamp(1, 9, 2.5, 0.10, 3),
          lambda t: 5.0, lambda t: 5.0, lambda t: 5.0, lambda t: 5.0]

# 板3 -> 端口8082: 通道1~6 电机振动(不同频率的较高频正弦)
BOARD3 = [sine(5, 2, 15), sine(5, 2, 18), sine(5, 2, 21),
          sine(5, 2, 24), sine(5, 2, 27), sine(5, 2, 30)]

# ---------------- 发送线程 ----------------

def sender(name, host, port, gens, rate, duration):
    period = 1.0 / rate
    while not STOP.is_set():
        # 等软件端"启动监听"（未监听则每2秒重试）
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
                    STATS[name] = i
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

def main():
    ap = argparse.ArgumentParser(description="模拟三块采集板向软件发送数据")
    ap.add_argument("--host", default="127.0.0.1", help="软件监听的IP(默认127.0.0.1)")
    ap.add_argument("--ports", default="8081,8083,8082",
                    help="三块板端口,顺序:板1,板2,板3 (默认 8081,8083,8082)")
    ap.add_argument("--rate", type=int, default=1000, help="发送频率Hz(默认1000)")
    ap.add_argument("--duration", type=float, default=0, help="持续秒数,0=无限(默认0)")
    args = ap.parse_args()

    p1, p2, p3 = (int(x) for x in args.ports.split(","))
    boards = [("板1", p1, BOARD1), ("板2", p2, BOARD2), ("板3", p3, BOARD3)]

    threads = [threading.Thread(target=sender, daemon=True,
                                args=(n, args.host, p, g, args.rate, args.duration))
               for n, p, g in boards]
    for th in threads:
        th.start()

    print(f"模拟器已启动: host={args.host} rate={args.rate}Hz duration="
          f"{args.duration or '无限'}，Ctrl+C 停止\n")
    try:
        last = {}
        while any(th.is_alive() for th in threads):
            time.sleep(5)
            with STATS_LOCK:
                snap = dict(STATS)
            line = "  ".join(f"{n}:{snap.get(n,0) - last.get(n,0):5d}帧/5s 总{snap.get(n,0)}"
                             for n, _, _ in boards)
            print(line)
            last = snap
    except KeyboardInterrupt:
        pass
    finally:
        STOP.set()
        for th in threads:
            th.join(timeout=3)
        print("\n模拟器已停止")

if __name__ == "__main__":
    main()
