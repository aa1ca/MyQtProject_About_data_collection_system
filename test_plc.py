#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""模拟 PLC（Modbus TCP 从站），测试 PLC 单独连接（自判模式，无需板卡）。

点表（与 plcworker.h 顶部常量一致，改动需两边同步）：
  FC03 读保持寄存器、单元号 1、起始地址 0、数量 25：
    寄存器 0~15 → 碟簧位移 1~16
    寄存器 16~19 → 油压 1~4
    寄存器 20~21 → 滑块速度 1~2（PLC 采）
    寄存器 22~23 → 滑块位移 1~2（PLC 采）
    寄存器 24    → 螺母温度
  换算（软件端）: 物理值 = int16 原始值 × 0.1，本模拟器存 round(物理值/0.1)

打击循环（时间从模拟器启动起算）：
  0~2s    空闲（数值恒定，供软件建立基准）
  之后    打击 10s + 空闲 6s 无限循环
  打击期间数值每拍变化都大于死区 0.3；空闲期间数值冻结不变

配合软件验证（自判模式，对应 2026-12-01 修改）：
  1. 系统设置页 PLC 行 IP 填 127.0.0.1、端口 502，只点 PLC 行的"启动连接"
     （不启动任何板卡）
  2. 状态栏 PLC 灯在收到有效应答后变绿（TCP 连上但点表错不会绿）
  3. 打击相位：碟簧/油压/温度三张图滚动填充，速度/位移图后 2 路滚动
  4. 打击满 8s 自动切一批；打击结束（静止 500ms）残余入库
     → "碟簧位移数据"/"油压数据"/"螺母温度数据"三表新增行
     （速度/位移表的 PLC 两列入库属第二阶段，当前不写）
  5. 每次新打击开始，PLC 曲线清空重画

用法:
  python test_plc.py                 (默认 0.0.0.0:502)
  python test_plc.py --port 1502     (502 被占用时，软件设置页同步改)
  Ctrl+C 停止
"""

import argparse
import math
import socket
import threading
import time

START = time.monotonic()
STATS = {"conn": 0, "req": 0}          # 连接数 / 已服务请求数
STATS_LOCK = threading.Lock()
STOP = threading.Event()

# 打击循环参数（秒）
LEAD_IDLE = 2.0      # 启动后先空闲多久（建立基准）
STRIKE_S = 10.0      # 每次打击时长（>8s 可验证自切批）
IDLE_S = 6.0         # 打击间隔
CYCLE = STRIKE_S + IDLE_S

REGS_LOCK = threading.Lock()
REGS = [40] * 25     # 原始值（物理值 4.0），空闲期间冻结
LAST = {"phase": None}

# ---------------- 相位与数值生成 ----------------

def phase(t):
    """返回 (相位名, 打击已进行秒数)"""
    if t < LEAD_IDLE:
        return ("idle", 0.0)
    u = t - LEAD_IDLE
    if u % CYCLE < STRIKE_S:
        return ("strike", u % CYCLE)
    return ("idle", 0.0)

def impact(i, t):
    """油压 1~4: 周期 2s 的冲击脉冲（打击液压脉动，0~9 MPa）"""
    period, width = 2.0, 0.2
    ph = (t + i * 0.05) % period
    if ph < width:
        return 1.0 + 8.0 * math.sin(math.pi * ph / width)
    return 1.0 + 0.2 * math.sin(2 * math.pi * 3 * t + i)

def make_registers(strike_t):
    """打击进行到第 strike_t 秒时的 25 路原始值（物理值 → round(值/0.1)）"""
    spring = [4.0 + 3.0 * math.sin(2 * math.pi * 1.0 * strike_t + i * math.pi / 8)
              for i in range(16)]
    pressure = [impact(i, strike_t) for i in range(4)]
    speed = [4.5 + 4.0 * math.sin(2 * math.pi * 1.5 * strike_t + i * math.pi / 2)
             for i in range(2)]
    dis = [4.0 + 3.0 * math.sin(2 * math.pi * 0.8 * strike_t + i * 0.5)
           for i in range(2)]
    temp = [25.0 + 0.5 * math.sin(2 * math.pi * 0.01 * strike_t)]  # 缓慢漂移
    vals = spring + pressure + speed + dis + temp
    return [int(round(v / 0.1)) & 0xFFFF for v in vals]

# ---------------- Modbus TCP 从站 ----------------

def recv_exact(sock, n):
    """收满 n 字节；对端断开返回 None"""
    buf = b""
    while len(buf) < n:
        chunk = sock.recv(n - len(buf))
        if not chunk:
            return None
        buf += chunk
    return buf

def handle_client(conn, addr):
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
                    t = time.monotonic() - START
                    name, strike_t = phase(t)
                    with REGS_LOCK:
                        if name != LAST["phase"]:
                            LAST["phase"] = name
                            n = int((t - LEAD_IDLE) // CYCLE) + 1
                            msg = (f">>> 第{n}次打击开始（{STRIKE_S:.0f}s，满8s自动切批）"
                                   if name == "strike"
                                   else "--- 打击结束，空闲（500ms后软件判停入库）")
                            print(f"[{time.strftime('%H:%M:%S')}] {msg}", flush=True)
                        if name == "strike":
                            REGS[:] = make_registers(strike_t)
                        regs = list(REGS)
                    resp = bytes([fc, qty * 2]) + b"".join(r.to_bytes(2, "big") for r in regs)
            else:
                resp = bytes([fc | 0x80, 0x01])               # ILLEGAL FUNCTION

            mbap = bytes([tid_hi, tid_lo, p_hi, p_lo,
                          (len(resp) + 1) >> 8, (len(resp) + 1) & 0xFF, unit])
            conn.sendall(mbap + resp)
            with STATS_LOCK:
                STATS["req"] += 1
    except OSError as e:
        if not STOP.is_set():
            print(f"[PLC] 连接异常({e})")
    finally:
        conn.close()
        print("[PLC] 主站断开，继续等待接入...")

def accept_loop(srv):
    while not STOP.is_set():
        try:
            conn, addr = srv.accept()
        except OSError:
            return
        with STATS_LOCK:
            STATS["conn"] += 1
        threading.Thread(target=handle_client, args=(conn, addr),
                         daemon=True).start()

def main():
    ap = argparse.ArgumentParser(description="模拟 PLC（Modbus TCP 从站，FC03 读 25 寄存器，打击/空闲循环）")
    ap.add_argument("--host", default="0.0.0.0", help="监听地址(默认0.0.0.0)")
    ap.add_argument("--port", type=int, default=502, help="监听端口(默认502，被占用时换高位)")
    args = ap.parse_args()

    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    try:
        srv.bind((args.host, args.port))
    except OSError as e:
        print(f"监听 {args.host}:{args.port} 失败: {e}")
        print("端口被占用时换 --port 1502，并在软件设置页同步改端口")
        return
    srv.listen(2)
    threading.Thread(target=accept_loop, args=(srv,), daemon=True).start()

    print(f"PLC 模拟器已启动: {args.host}:{args.port}，Ctrl+C 停止")
    print(f"打击循环: 先空闲{LEAD_IDLE:.0f}s → 打击{STRIKE_S:.0f}s + 空闲{IDLE_S:.0f}s 循环\n")
    try:
        while True:
            time.sleep(5)
            with STATS_LOCK:
                conn, req = STATS["conn"], STATS["req"]
            print(f"  连接数:{conn}  累计应答:{req}")
    except KeyboardInterrupt:
        pass
    finally:
        STOP.set()
        srv.close()
        print("\n模拟器已停止")

if __name__ == "__main__":
    main()
