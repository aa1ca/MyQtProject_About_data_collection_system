#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""自判模式测试用 PLC 模拟器（Modbus TCP 从站，25 寄存器，相位可控）。

点表与 plcworker.h 一致：FC03、单元 1、起始 0、数量 25
（0~15 碟簧、16~19 油压、20~21 速度、22~23 位移、24 温度）。

相位（相对启动秒数，验证 PLC 自判打击开始/结束/切批）：
  0-3    空闲（数值恒定）
  3-13   活动（每次请求数值随机游走 > 死区，模拟一次 10s 打击）
  13-21  空闲（500ms 静默后应关窗入库）
  21-26  活动（第二次打击，验证自判模式关了还能再开）
  26-    空闲

用法: python sim_plc.py [--port 15020]
"""
import argparse
import math
import socket
import threading
import time

START = time.monotonic()
PHASES = [(0, 3, "idle"), (3, 13, "active"), (13, 21, "idle"),
          (21, 26, "active"), (26, 1e9, "idle")]
state = [40] * 25            # 原始值，物理值 = raw*0.1 → 4.0
last_phase = [None]
lock = threading.Lock()


def phase(t):
    for a, b, name in PHASES:
        if a <= t < b:
            return name
    return "idle"


def step_active(t):
    """活动相位：正弦波形，20Hz 轮询下每拍变化 9~22 个原始码（均大于死区 3），不会饱和。"""
    state[0] = int(round(40 + 30 * math.sin(2 * math.pi * 1.0 * t)))    # 碟簧1
    state[16] = int(round(40 + 35 * math.sin(2 * math.pi * 2.0 * t)))   # 油压1
    state[20] = int(round(40 + 30 * math.sin(2 * math.pi * 1.5 * t)))   # 速度1
    state[22] = int(round(40 + 30 * math.sin(2 * math.pi * 1.2 * t)))   # 位移1


def recv_exact(sock, n):
    buf = b""
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            return None
        buf += chunk
    return buf


def handle(conn):
    while True:
        head = recv_exact(conn, 7)
        if head is None:
            return
        tid_hi, tid_lo, p_hi, p_lo, l_hi, l_lo, unit = head
        pdu_len = (l_hi << 8 | l_lo) - 1
        if pdu_len < 1:
            continue
        pdu = recv_exact(conn, pdu_len)
        if pdu is None:
            return
        fc = pdu[0]
        if fc == 3 and len(pdu) == 5 and (pdu[3] << 8 | pdu[4]) == 25:
            with lock:
                ph = phase(time.monotonic() - START)
                if ph != last_phase[0]:
                    last_phase[0] = ph
                    print(f"[SIM {time.strftime('%H:%M:%S')}] phase -> {ph}", flush=True)
                if ph == "active":
                    step_active(time.monotonic() - START)
                regs = list(state)
            resp = bytes([fc, 50]) + b"".join(v.to_bytes(2, "big") for v in regs)
        else:
            resp = bytes([fc | 0x80, 0x02])
        mbap = bytes([tid_hi, tid_lo, p_hi, p_lo,
                      (len(resp) + 1) >> 8, (len(resp) + 1) & 0xFF, unit])
        conn.sendall(mbap + resp)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=15020)
    args = ap.parse_args()

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("127.0.0.1", args.port))
    srv.listen(2)
    print(f"[SIM] listening 127.0.0.1:{args.port}", flush=True)
    while True:
        conn, addr = srv.accept()
        print(f"[SIM] master connected {addr}", flush=True)
        threading.Thread(target=handle, args=(conn,), daemon=True).start()


if __name__ == "__main__":
    main()
