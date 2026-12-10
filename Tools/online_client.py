#!/usr/bin/env python3
"""Jogador 2 (ou 3, 4) pela rede, no PC, para testar o online do Strikers X360 com um console só.

  python -I Tools/online_client.py [IP do console] [--porta 47340] [--auto]

Sem IP (ou com "procurar"), procura sozinho o console na rede de casa (os 254 enderecos da mesma rede do PC).

Sem controle de Xbox no PC, o teclado faz o papel do controle (lista das teclas na tela ao abrir).

O console roda o jogo como host (game:\\strikers_online.txt com papel=host). Este programa não roda o jogo: entra no
lugar de um console cliente, manda os botões de um controle ligado no PC (ou toques automáticos com --auto) e recebe
do host os botões de todos, quadro a quadro, como um console faria. Mostra a cada 2 s os quadros por segundo, o atraso
e a espera. Protocolo: Source/xenon/platform/xe_net.cpp.
"""
import ctypes, math, socket, struct, sys, time

T_INPUT, T_FRAMES, T_HELLO, T_WELCOME = 1, 2, 3, 4
SEND = 16
PAD = 8


def header(t, slot, count, frame):
    return b"STRK" + bytes([1, t, slot, count]) + struct.pack(">I", frame)


# ------------------------------------------------------------------ controle do PC (XInput), igual ao xe_input.cpp
class XGamepad(ctypes.Structure):
    _fields_ = [("wButtons", ctypes.c_ushort), ("bLeftTrigger", ctypes.c_ubyte), ("bRightTrigger", ctypes.c_ubyte),
                ("sThumbLX", ctypes.c_short), ("sThumbLY", ctypes.c_short), ("sThumbRX", ctypes.c_short),
                ("sThumbRY", ctypes.c_short)]


class XState(ctypes.Structure):
    _fields_ = [("dwPacketNumber", ctypes.c_uint), ("Gamepad", XGamepad)]


def load_xinput():
    for name in ("xinput1_4", "xinput1_3", "xinput9_1_0"):
        try:
            return ctypes.windll.LoadLibrary(name)
        except OSError:
            pass
    return None


def stick(x, y):
    fx, fy = x / 32767.0, y / 32767.0
    m = math.hypot(fx, fy)
    if m < 0.24:
        return 0, 0
    s = (min(m, 1.0) - 0.24) / (1.0 - 0.24) / m
    clamp = lambda v: max(-127, min(127, int(v * s * 127.0)))
    return clamp(fx), clamp(fy)


def read_pc_pad(xi):
    st = XState()
    if xi is None or xi.XInputGetState(0, ctypes.byref(st)) != 0:
        return bytes(PAD)
    g = st.Gamepad
    w = g.wButtons
    b = 0
    for bit, gc in ((0x0004, 0x0001), (0x0008, 0x0002), (0x0002, 0x0004), (0x0001, 0x0008), (0x0200, 0x0010),
                    (0x1000, 0x0100), (0x2000, 0x0200), (0x4000, 0x0400), (0x8000, 0x0800), (0x0010, 0x1000)):
        if w & bit:
            b |= gc
    if g.bRightTrigger > 200:
        b |= 0x0020
    if g.bLeftTrigger > 200:
        b |= 0x0040
    sx, sy = stick(g.sThumbLX, g.sThumbLY)
    cx, cy = stick(g.sThumbRX, g.sThumbRY)
    return struct.pack(">Hbbbb", b, sx, sy, cx, cy) + bytes([g.bLeftTrigger, g.bRightTrigger])


# ------------------------------------------------------------------ teclado do PC
KEYS_HELP = """teclas (o teclado vale mesmo com a janela atras de outra):
  setas ou W A S D ... analogico (andar / menus)
  ESPACO ou K ........ A        L ........ B
  J .................. X        I ........ Y
  U .................. Z        ENTER .... START
  SHIFT .............. R        CTRL ..... L
  feche a janela para sair"""

_user32 = ctypes.windll.user32 if hasattr(ctypes, "windll") else None


def _down(vk):
    return _user32 is not None and (_user32.GetAsyncKeyState(vk) & 0x8000) != 0


def read_keyboard():
    b = 0
    for vks, gc in (((0x20, 0x4B), 0x0100), ((0x4C,), 0x0200), ((0x4A,), 0x0400), ((0x49,), 0x0800),
                    ((0x55,), 0x0010), ((0x0D,), 0x1000), ((0x10,), 0x0020), ((0x11,), 0x0040)):
        if any(_down(v) for v in vks):
            b |= gc
    sx = (127 if _down(0x27) or _down(0x44) else 0) - (127 if _down(0x25) or _down(0x41) else 0)
    sy = (127 if _down(0x26) or _down(0x57) else 0) - (127 if _down(0x28) or _down(0x53) else 0)
    sx, sy = max(-127, min(127, sx)), max(-127, min(127, sy))
    tl = 255 if b & 0x0040 else 0
    tr = 255 if b & 0x0020 else 0
    return struct.pack(">Hbbbb", b, sx, sy, 0, 0) + bytes([tl, tr])


def read_pc_input(xi):
    """Controle de Xbox do PC (se houver) somado ao teclado."""
    p = read_pc_pad(xi)
    k = read_keyboard()
    b = struct.unpack(">H", p[:2])[0] | struct.unpack(">H", k[:2])[0]
    stick_l = p[2:4] if p[2:4] != bytes(2) else k[2:4]
    return struct.pack(">H", b) + stick_l + p[4:6] + bytes([max(p[6], k[6]), max(p[7], k[7])])


def local_ip():
    """IP deste PC na rede de casa (nenhum pacote sai: connect de UDP so escolhe a interface)."""
    try:
        t = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        t.connect(("192.168.255.255", 9))
        ip = t.getsockname()[0]
        t.close()
        return ip if not ip.startswith("127.") else None
    except OSError:
        return None


def auto_pad(frame):
    b = 0x0100 if frame % 60 < 5 else 0          # A por 5 quadros a cada 2 s
    sx = int(80 * math.sin(frame / 45.0))        # analógico indo e voltando
    return struct.pack(">Hbbbb", b, sx, 0, 0, 0) + bytes([0, 0])


def main():
    args = sys.argv[1:]
    if args and args[0] in ("-h", "--help", "/?"):
        print(__doc__)
        return 1
    host = args[0] if args and not args[0].startswith("--") and args[0] != "procurar" else None
    port = int(args[args.index("--porta") + 1]) if "--porta" in args else 47340
    auto = "--auto" in args
    xi = None if auto else load_xinput()
    if auto:
        print("controle: toques automaticos (A a cada 2 s)")
    else:
        st = XState()
        has_pad = xi is not None and xi.XInputGetState(0, ctypes.byref(st)) == 0
        print("controle:", "controle de Xbox do PC + teclado" if has_pad else "teclado")
        print(KEYS_HELP)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("0.0.0.0", 0))
    sock.setblocking(False)
    my_port = sock.getsockname()[1]   # vai no pedido de entrada (o Xenia troca os bytes da porta de origem)
    if host:
        targets = [host]
        print("conectando a %s:%d ..." % (host, port))
    else:
        mine_ip = local_ip()
        if not mine_ip:
            print("nao achei a rede deste PC; rode com o IP do console")
            return 1
        base = mine_ip.rsplit(".", 1)[0]
        targets = ["%s.%d" % (base, i) for i in range(1, 255) if "%s.%d" % (base, i) != mine_ip]
        print("PC em %s; procurando o console em %s.1 a %s.254 (o jogo precisa estar aberto no console) ..." %
              (mine_ip, base, base))

    slot = None
    delay = 4
    hello = header(T_HELLO, 0, 0, 0) + struct.pack(">H", my_port)
    last_hello, started, warned = 0.0, time.time(), False
    while slot is None:
        now = time.time()
        if now - last_hello > (0.5 if host else 1.0):
            for t in targets:
                try:
                    sock.sendto(hello, (t, port))
                except OSError:
                    pass
            last_hello = now
        if not warned and now - started > 20:
            print("nada ainda. Confira: o jogo aberto no console (parado no inicio), o strikers_online.txt na pasta do")
            print("jogo e o console ligado na mesma rede deste PC. Continuo tentando...")
            warned = True
        try:
            data, src = sock.recvfrom(1500)
        except BlockingIOError:
            time.sleep(0.005)
            continue
        except ConnectionResetError:
            continue
        if len(data) >= 13 and data[:4] == b"STRK" and data[5] == T_WELCOME:
            slot, players, delay = data[6], data[7], data[12]
            host = src[0]
            print("console encontrado em %s" % host)
            print("entrei como jogador %d de %d, atraso %d quadros" % (slot + 1, players, delay))
    addr = (host, port)

    mine = {}            # quadro -> 8 bytes
    my_last = delay      # quadros <= atraso não têm botões
    done = 0             # último quadro completo recebido do host
    last_send = 0.0
    stats_t, stats_frames, last_frame_time = time.time(), 0, time.time()
    while True:
        try:
            while True:
                data, _ = sock.recvfrom(1500)
                if len(data) >= 12 and data[:4] == b"STRK" and data[5] == T_FRAMES:
                    frame = struct.unpack(">I", data[8:12])[0]
                    if frame > done:
                        stats_frames += frame - done
                        done = frame
                        last_frame_time = time.time()
        except (BlockingIOError, ConnectionResetError):
            pass
        # os meus botões vão até o quadro done+atraso
        while my_last < done + delay:
            my_last += 1
            mine[my_last] = auto_pad(my_last) if auto else read_pc_input(xi)
            mine.pop(my_last - 256, None)
        now = time.time()
        if now - last_send > 0.016 or my_last == done + delay:
            first = max(my_last - SEND + 1, 1)
            body = b"".join(mine.get(f, bytes(PAD)) for f in range(first, my_last + 1))
            sock.sendto(header(T_INPUT, slot, my_last - first + 1, my_last) + body, addr)
            last_send = now
        if now - stats_t >= 2.0:
            print("quadro %d  |  %.1f quadros/s  |  ultimo conjunto ha %d ms" %
                  (done, stats_frames / (now - stats_t), int((now - last_frame_time) * 1000)))
            stats_t, stats_frames = now, 0
        time.sleep(0.002)


if __name__ == "__main__":
    sys.exit(main())
