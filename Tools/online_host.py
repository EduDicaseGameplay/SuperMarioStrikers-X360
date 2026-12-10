#!/usr/bin/env python3
"""PC como HOST (jogador 1) para testar um console como CLIENTE (jogador 2), com um console so.

  python -I Tools/online_host.py [--porta 47340] [--atraso 4] [--auto]

O console roda o jogo com papel=cliente (sem host=IP ele procura o host sozinho na rede de casa). Este programa nao
roda o jogo: faz o papel do console host do online, junta os botoes do PC (teclado ou controle de Xbox, como o
online_client.py) com os do console e devolve o conjunto de cada quadro, a 30 por segundo. Protocolo:
Source/xenon/platform/xe_net.cpp.
"""
import os, socket, struct, sys, time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import online_client as oc  # noqa: E402  (mesmas teclas, mesmo controle, mesmo cabecalho)

MAXP = 4


def main():
    args = sys.argv[1:]
    if args and args[0] in ("-h", "--help", "/?"):
        print(__doc__)
        return 1
    port = int(args[args.index("--porta") + 1]) if "--porta" in args else 47340
    delay = int(args[args.index("--atraso") + 1]) if "--atraso" in args else 4
    auto = "--auto" in args
    xi = None if auto else oc.load_xinput()
    if auto:
        print("controle: toques automaticos (A a cada 2 s)")
    else:
        print("controle: teclado (ou controle de Xbox do PC)")
        print(oc.KEYS_HELP)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.bind(("0.0.0.0", port))
    sock.setblocking(False)
    print("PC host em %s, porta %d. Abra o jogo no console com papel=cliente ..." % (oc.local_ip() or "?", port))

    peer = None
    pads = {}        # quadro -> [8 bytes x 4]
    theirs = {}      # quadro -> 8 bytes do console
    done = 0
    start = None
    last_send = 0.0
    stats_t, stats_frames, waits = time.time(), 0, 0

    def frames_packet():
        n = min(done, oc.SEND)
        body = b"".join(b"".join(pads[f]) for f in range(done - n + 1, done + 1))
        return oc.header(oc.T_FRAMES, 0, n, done) + body

    while True:
        try:
            while True:
                data, src = sock.recvfrom(1500)
                if len(data) < 12 or data[:4] != b"STRK" or data[4] != 1:
                    continue
                t, who, count = data[5], data[6], data[7]
                frame = struct.unpack(">I", data[8:12])[0]
                if t == oc.T_HELLO:
                    if peer is None or peer == src:
                        if peer is None:
                            print("console entrou como jogador 2 (%s:%d)" % src)
                        peer = src
                        sock.sendto(oc.header(oc.T_WELCOME, 1, 2, 0) + bytes([delay]), src)
                elif t == oc.T_INPUT and src == peer and who == 1 and len(data) >= 12 + count * oc.PAD:
                    for i in range(count):
                        f = frame - count + 1 + i
                        if f > done:
                            theirs[f] = data[12 + i * oc.PAD:12 + (i + 1) * oc.PAD]
        except (BlockingIOError, ConnectionResetError):
            pass
        now = time.time()
        if peer is not None:
            if start is None:
                start = now
            # fecha o proximo quadro quando os botoes do console chegaram e o relogio de 30 por segundo deixa
            f = done + 1
            if now >= start + f / 30.0:
                if f <= delay or f in theirs:
                    mine = bytes(oc.PAD) if f <= delay else (oc.auto_pad(f) if auto else oc.read_pc_input(xi))
                    other = bytes(oc.PAD) if f <= delay else theirs.pop(f)
                    pads[f] = [mine, other, bytes(oc.PAD), bytes(oc.PAD)]
                    pads.pop(f - 256, None)
                    done = f
                    stats_frames += 1
                    sock.sendto(frames_packet(), peer)
                    last_send = now
                else:
                    waits += 1
            if done and now - last_send > 0.016:
                sock.sendto(frames_packet(), peer)
                last_send = now
        if now - stats_t >= 2.0:
            if peer is None:
                print("esperando o console ...")
            else:
                print("quadro %d  |  %.1f quadros/s" % (done, stats_frames / (now - stats_t)))
            stats_t, stats_frames = now, 0
        time.sleep(0.002)


if __name__ == "__main__":
    sys.exit(main())
