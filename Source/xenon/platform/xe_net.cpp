// Online por lockstep (estudo F2, Documentation/ESTUDO_ONLINE.md). Ligado por game:\strikers_online.txt:
//   papel=host | cliente      host=192.168.0.10 (cliente)      porta=47340      jogadores=2      atraso=4
// Todos rodam o mesmo jogo. A cada quadro do jogo T, cada máquina manda seus botões para o quadro T+atraso; o host junta
// os de todos e devolve o conjunto do quadro; ninguém passa do quadro T sem o conjunto de T. Tempo e semente seguem o
// número do quadro (xe_lockstep: patch 63, patch 64 para o som), então todas jogam a mesma partida.
// Rede: UDP sem Xbox Live, aberta como o port de Mario Kart 64 da base de conhecimento abre num console RGH/freeboot:
// funções do xam.xex por número (contexto "título" 1; se a opção 0x5801 de socket sem criptografia for recusada com
// WSAEACCES, contexto "sistema" 2). Pacotes com bytes explícitos, nunca estruturas nativas.
#include <xtl.h>
#include <winsockx.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include "xe_platform.h"

extern "C" DWORD XexGetModuleHandle(PSZ moduleName, PHANDLE hand);
extern "C" DWORD XexGetProcedureAddress(HANDLE hand, DWORD dwOrdinal, PVOID Address);
extern "C" void xe_irq_run(void);
extern "C" int xe_input_read(int port, unsigned short* buttons, signed char* sx, signed char* sy, signed char* cx,
                             signed char* cy, unsigned char* tl, unsigned char* tr);

namespace
{
// ------------------------------------------------------------------ rede do sistema (xam.xex)
const DWORD kTitle = 1, kSysApp = 2, kNetDllVersion = 0x20530800;
DWORD s_xnc = kTitle;
typedef int(__cdecl* FnXNetStartupOld)(DWORD, XNetStartupParams*);
typedef int(__cdecl* FnXNetStartupNew)(DWORD, XNetStartupParams*, DWORD);
typedef int(__cdecl* FnWSAStartupOld)(DWORD, WORD, WSADATA*);
typedef int(__cdecl* FnWSAStartupNew)(DWORD, WORD, WSADATA*, DWORD);
typedef SOCKET(__cdecl* FnSocket)(DWORD, int, int, int);
typedef int(__cdecl* FnClose)(DWORD, SOCKET);
typedef int(__cdecl* FnIoctl)(DWORD, SOCKET, long, u_long*);
typedef int(__cdecl* FnSetOpt)(DWORD, SOCKET, int, int, const char*, int);
typedef int(__cdecl* FnBind)(DWORD, SOCKET, const sockaddr*, int);
typedef int(__cdecl* FnRecvFrom)(DWORD, SOCKET, char*, int, int, sockaddr*, int*);
typedef int(__cdecl* FnSendTo)(DWORD, SOCKET, const char*, int, int, const sockaddr*, int);
typedef int(__cdecl* FnWSAError)(void);
typedef DWORD(__cdecl* FnXnAddr)(DWORD, XNADDR*);
FnXNetStartupOld s_xnetOld;
FnXNetStartupNew s_xnetNew;
FnWSAStartupOld s_wsaOld;
FnWSAStartupNew s_wsaNew;
FnSocket s_socket;
FnClose s_close;
FnIoctl s_ioctl;
FnSetOpt s_setopt;
FnBind s_bind;
FnRecvFrom s_recvfrom;
FnSendTo s_sendto;
FnWSAError s_wsaError;
FnXnAddr s_xnAddr;

DWORD proc(HANDLE h, DWORD ord)
{
    DWORD p = 0;
    return XexGetProcedureAddress(h, ord, &p) == 0 ? p : 0;
}

bool resolve(void)
{
    HANDLE h = 0;
    if (XexGetModuleHandle((PSZ) "xam.xex", &h) != 0 || !h)
        return false;
    s_wsaOld = (FnWSAStartupOld)proc(h, 0x01);
    s_socket = (FnSocket)proc(h, 0x03);
    s_close = (FnClose)proc(h, 0x04);
    s_ioctl = (FnIoctl)proc(h, 0x06);
    s_setopt = (FnSetOpt)proc(h, 0x07);
    s_bind = (FnBind)proc(h, 0x0B);
    s_recvfrom = (FnRecvFrom)proc(h, 0x14);
    s_sendto = (FnSendTo)proc(h, 0x18);
    s_wsaError = (FnWSAError)proc(h, 0x1B);
    s_wsaNew = (FnWSAStartupNew)proc(h, 0x24);
    s_xnetOld = (FnXNetStartupOld)proc(h, 0x33);
    s_xnetNew = (FnXNetStartupNew)proc(h, 0x50);
    s_xnAddr = (FnXnAddr)proc(h, 0x49);  // XNetGetTitleXnAddr: o IP deste console, para o log
    return (s_xnetOld || s_xnetNew) && (s_wsaOld || s_wsaNew) && s_socket && s_close && s_ioctl && s_setopt && s_bind &&
           s_recvfrom && s_sendto && s_wsaError;
}

bool startup(DWORD xnc)
{
    XNetStartupParams p;
    memset(&p, 0, sizeof(p));
    p.cfgSizeOfStruct = sizeof(p);
    p.cfgFlags = XNET_STARTUP_BYPASS_SECURITY;
    int e = xnc == kSysApp && s_xnetOld ? s_xnetOld(xnc, &p)
            : s_xnetNew                 ? s_xnetNew(xnc, &p, kNetDllVersion)
                                        : s_xnetOld(xnc, &p);
    if (e)
    {
        xe_log("[net] XNetStartup falhou (contexto %u, erro %d)", (unsigned)xnc, e);
        return false;
    }
    WSADATA w;
    e = s_wsaNew ? s_wsaNew(xnc, MAKEWORD(2, 2), &w, xnc == kSysApp ? 2 : kNetDllVersion) : s_wsaOld(xnc, MAKEWORD(2, 2), &w);
    if (e)
    {
        xe_log("[net] WSAStartup falhou (contexto %u, erro %d)", (unsigned)xnc, e);
        return false;
    }
    return true;
}

SOCKET s_sock = INVALID_SOCKET;

bool open_socket(unsigned short port)
{
    if (!resolve())
    {
        xe_log("[net] funcoes de rede do xam.xex nao encontradas");
        return false;
    }
    for (int attempt = 0; attempt < 2; attempt++)
    {
        s_xnc = attempt == 0 ? kTitle : kSysApp;
        if (!startup(s_xnc))
            return false;
        s_sock = s_socket(s_xnc, AF_INET, SOCK_DGRAM, IPPROTO_UDP);
        if (s_sock == INVALID_SOCKET)
        {
            xe_log("[net] socket falhou (contexto %u, wsa %d)", (unsigned)s_xnc, s_wsaError());
            return false;
        }
        BOOL raw = TRUE;
        if (s_setopt(s_xnc, s_sock, SOL_SOCKET, 0x5801, (const char*)&raw, sizeof(raw)) == 0)
            break;
        const int err = s_wsaError();
        xe_log("[net] opcao 0x5801 recusada (contexto %u, wsa %d)", (unsigned)s_xnc, err);
        if (attempt == 0 && err == 10013)
        {
            s_close(s_xnc, s_sock);
            s_sock = INVALID_SOCKET;
            continue;  // tenta como sistema, como o Mario Kart 64
        }
        break;  // segue sem ela (no Xenia a opção não existe; na LAN pode bastar)
    }
    int buf = 128 * 1024;
    s_setopt(s_xnc, s_sock, SOL_SOCKET, SO_RCVBUF, (const char*)&buf, sizeof(buf));
    s_setopt(s_xnc, s_sock, SOL_SOCKET, SO_SNDBUF, (const char*)&buf, sizeof(buf));
    sockaddr_in a;
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(port);
    if (s_bind(s_xnc, s_sock, (sockaddr*)&a, sizeof(a)) != 0)
    {
        xe_log("[net] bind na porta %u falhou (wsa %d)", (unsigned)port, s_wsaError());
        return false;
    }
    u_long nb = 1;
    s_ioctl(s_xnc, s_sock, FIONBIO, &nb);
    xe_log("[net] UDP %u pronto (contexto %u)", (unsigned)port, (unsigned)s_xnc);
    return true;
}

// ------------------------------------------------------------------ estado do lockstep
enum
{
    kRing = 256,          // quadros guardados
    kSend = 16,           // quadros repetidos em cada pacote (pacote perdido não trava)
    kMaxPlayers = 4,
    kPadBytes = 8,        // botões (2), analógico (2), C-stick (2), gatilhos (2)
    kHeader = 12,
    T_INPUT = 1,          // cliente -> host: os seus botões dos últimos quadros
    T_FRAMES = 2,         // host -> clientes: os conjuntos completos dos últimos quadros
    T_HELLO = 3,          // cliente -> host: quero entrar
    T_WELCOME = 4         // host -> cliente: o seu lugar, quantos jogadores, o atraso
};
int s_role = -1;          // -1 não lido, 0 desligado, 1 host, 2 cliente
unsigned s_players = 2, s_delay = 4, s_mySlot = 0;
unsigned short s_port = 47340;
sockaddr_in s_hostAddr;
bool s_discover = false;  // cliente sem host=IP: procura o host na rede de casa (os 254 endereços da mesma rede)
sockaddr_in s_peer[kMaxPlayers];
bool s_peerOk[kMaxPlayers];
unsigned char s_pad[kRing][kMaxPlayers][kPadBytes];
bool s_have[kRing][kMaxPlayers];   // botões deste jogador neste quadro chegaram
unsigned s_haveFrame[kRing][kMaxPlayers];
bool s_frameDone[kRing];          // conjunto completo (host: montado; cliente: recebido)
unsigned s_frameDoneAt[kRing];
unsigned s_lastDone = 0;          // último quadro completo
// Quem sumiu: sem pacote dele por kGoneMs, o jogo segue sem ele (botões soltos no lugar dele) em vez de travar. Sem
// quadros novos o 360 nem mostra o menu do botão Guide, e o único jeito de sair era desligar o console.
const DWORD kGoneMs = 10000;  // folga para uma carga mais lenta num dos consoles
DWORD s_lastSeen[kMaxPlayers];    // host: de cada cliente; cliente: [0] = do host
bool s_gone[kMaxPlayers];
unsigned s_lastLocal = 0;         // último quadro com os botões locais gravados

inline unsigned slot(unsigned f) { return f % kRing; }
void put32(unsigned char* p, unsigned v) { p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16); p[2] = (unsigned char)(v >> 8); p[3] = (unsigned char)v; }
unsigned get32(const unsigned char* p) { return (unsigned)p[0] << 24 | (unsigned)p[1] << 16 | (unsigned)p[2] << 8 | p[3]; }

void header(unsigned char* p, unsigned type, unsigned slotNo, unsigned count, unsigned frame)
{
    p[0] = 'S'; p[1] = 'T'; p[2] = 'R'; p[3] = 'K';
    p[4] = 1;  // versão do protocolo
    p[5] = (unsigned char)type;
    p[6] = (unsigned char)slotNo;
    p[7] = (unsigned char)count;
    put32(p + 8, frame);
}

void send_to(const sockaddr_in& to, const unsigned char* p, int n)
{
    const int r = s_sendto(s_xnc, s_sock, (const char*)p, n, 0, (const sockaddr*)&to, sizeof(to));
    static int logged = 0;
    if (logged < 6 && r != n)
    {
        logged++;
        const unsigned char* a = (const unsigned char*)&to;
        xe_log("[net] envio falhou: %d de %d bytes (wsa %d) para %02X%02X %02X%02X %u.%u.%u.%u", r, n, s_wsaError(), a[0],
               a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
    }
}

bool have_input(unsigned f, unsigned who)
{
    if (f <= s_delay)
        return true;  // os primeiros quadros não têm botões (ninguém apertou antes do atraso)
    return s_have[slot(f)][who] && s_haveFrame[slot(f)][who] == f;
}

void store_input(unsigned f, unsigned who, const unsigned char* pad)
{
    memcpy(s_pad[slot(f)][who], pad, kPadBytes);
    s_have[slot(f)][who] = true;
    s_haveFrame[slot(f)][who] = f;
}

void send_frames_to(const sockaddr_in& to)
{
    unsigned char pkt[kHeader + kSend * kMaxPlayers * kPadBytes];
    unsigned n = s_lastDone < kSend ? s_lastDone : kSend;
    header(pkt, T_FRAMES, 0, n, s_lastDone);
    unsigned char* w = pkt + kHeader;
    for (unsigned f = s_lastDone - n + 1; f <= s_lastDone && n; f++)
        for (unsigned p = 0; p < kMaxPlayers; p++, w += kPadBytes)
            memcpy(w, s_pad[slot(f)][p], kPadBytes);
    send_to(to, pkt, (int)(w - pkt));
}

void send_inputs(void)
{
    unsigned char pkt[kHeader + kSend * kPadBytes];
    const unsigned newest = s_lastLocal;
    unsigned n = newest < kSend ? newest : kSend;
    header(pkt, T_INPUT, s_mySlot, n, newest);
    unsigned char* w = pkt + kHeader;
    for (unsigned f = newest - n + 1; f <= newest && n; f++, w += kPadBytes)
        memcpy(w, s_pad[slot(f)][s_mySlot], kPadBytes);
    send_to(s_hostAddr, pkt, (int)(w - pkt));
}

// contagem do que chega, para o log de espera (diz se algum pacote chega a este console)
unsigned s_rxAll, s_rxOther, s_rxErr;
int s_rxLastErr;

void receive(void)
{
    unsigned char pkt[1500];
    for (int guard = 0; guard < 256; guard++)
    {
        sockaddr_in from;
        int flen = sizeof(from);
        const int n = s_recvfrom(s_xnc, s_sock, (char*)pkt, sizeof(pkt), 0, (sockaddr*)&from, &flen);
        if (n < 0)
        {
            const int err = s_wsaError();
            if (err == WSAEWOULDBLOCK)
                return;  // nada mais (socket sem bloqueio)
            s_rxErr++;
            s_rxLastErr = err;
            continue;  // erro de um pacote (ex.: 10054); os outros seguem
        }
        s_rxAll++;
        if (n < kHeader || pkt[0] != 'S' || pkt[1] != 'T' || pkt[2] != 'R' || pkt[3] != 'K' || pkt[4] != 1)
        {
            if (!s_rxOther++)
                xe_log("[net] pacote estranho de %u.%u.%u.%u:%u (%d bytes)", from.sin_addr.s_net, from.sin_addr.s_host,
                       from.sin_addr.s_lh, from.sin_addr.s_impno, (unsigned)ntohs(from.sin_port), n);
            continue;
        }
        const unsigned type = pkt[5], who = pkt[6], count = pkt[7], frame = get32(pkt + 8);
        if (s_role == 1 && type == T_HELLO)
        {
            // O pedido traz a porta do cliente. O Xenia devolve a porta de origem com os bytes trocados: com exatamente
            // essa troca, vale a do pedido. Numa rede de verdade (roteador no meio) vale sempre a de origem.
            if (n >= kHeader + 2)
            {
                const unsigned short said = (unsigned short)(pkt[kHeader] << 8 | pkt[kHeader + 1]);
                const unsigned short seen = ntohs(from.sin_port);
                if (said != seen && (unsigned short)(seen << 8 | seen >> 8) == said)
                    from.sin_port = htons(said);
            }
            // um lugar livre (ou o mesmo, se o pacote se repetir)
            unsigned got = 0;
            for (unsigned p = 1; p < s_players && !got; p++)
                if (s_peerOk[p] && s_peer[p].sin_addr.s_addr == from.sin_addr.s_addr && s_peer[p].sin_port == from.sin_port)
                    got = p;
            for (unsigned p = 1; p < s_players && !got; p++)
                if (!s_peerOk[p])
                {
                    s_peer[p] = from;
                    s_peerOk[p] = true;
                    s_lastSeen[p] = GetTickCount();
                    got = p;
                    xe_log("[net] jogador %u entrou (%u.%u.%u.%u:%u)", p + 1, from.sin_addr.s_net, from.sin_addr.s_host,
                           from.sin_addr.s_lh, from.sin_addr.s_impno, (unsigned)ntohs(from.sin_port));
                }
            if (got)
            {
                unsigned char w[kHeader + 1];
                header(w, T_WELCOME, got, s_players, 0);
                w[kHeader] = (unsigned char)s_delay;
                send_to(from, w, sizeof(w));
                static int dumped = 0;
                if (!dumped++)
                {
                    const unsigned char* a = (const unsigned char*)&from;
                    xe_log("[net] endereco do pedido (bytes): %02X %02X | %02X %02X | %u.%u.%u.%u (tamanho %d)", a[0], a[1],
                           a[2], a[3], a[4], a[5], a[6], a[7], flen);
                }
            }
        }
        else if (s_role == 1 && type == T_INPUT && who > 0 && who < s_players && n >= kHeader + (int)count * kPadBytes)
        {
            if (s_peerOk[who] && s_peer[who].sin_addr.s_addr == from.sin_addr.s_addr)
                s_lastSeen[who] = GetTickCount();
            for (unsigned i = 0; i < count; i++)
            {
                const unsigned f = frame - count + 1 + i;
                if (f > s_lastDone)  // os já fechados não mudam
                    store_input(f, who, pkt + kHeader + i * kPadBytes);
            }
        }
        else if (s_role == 2 && type == T_WELCOME && s_mySlot == 0 && n >= kHeader + 1)
        {
            s_mySlot = who;
            s_lastSeen[0] = GetTickCount();
            if (s_discover)  // o IP de quem respondeu; a porta é a fixa do host (no Xenia a de origem vem trocada)
            {
                s_hostAddr = from;
                s_hostAddr.sin_port = htons(s_port);
                xe_log("[net] host encontrado em %u.%u.%u.%u", from.sin_addr.s_net, from.sin_addr.s_host,
                       from.sin_addr.s_lh, from.sin_addr.s_impno);
            }
            s_players = count;
            s_delay = pkt[kHeader];
            xe_log("[net] entrei como jogador %u de %u (atraso %u quadros)", s_mySlot + 1, s_players, s_delay);
        }
        else if (s_role == 2 && type == T_FRAMES && n >= kHeader + (int)count * kMaxPlayers * kPadBytes)
        {
            s_lastSeen[0] = GetTickCount();
            for (unsigned i = 0; i < count; i++)
            {
                const unsigned f = frame - count + 1 + i;
                if (f <= s_lastDone && s_frameDone[slot(f)] && s_frameDoneAt[slot(f)] == f)
                    continue;
                for (unsigned p = 0; p < kMaxPlayers; p++)
                    memcpy(s_pad[slot(f)][p], pkt + kHeader + (i * kMaxPlayers + p) * kPadBytes, kPadBytes);
                s_frameDone[slot(f)] = true;
                s_frameDoneAt[slot(f)] = f;
            }
        }
    }
}

void read_config(void)
{
    s_role = 0;
    FILE* f = fopen("game:\\strikers_online.txt", "rb");
    if (!f)
        return;
    char line[160], host[64] = "";
    while (fgets(line, sizeof(line), f))
    {
        char k[32], v[96];
        if (sscanf(line, " %31[^= ] = %95s", k, v) != 2)
            continue;
        if (!strcmp(k, "papel"))
            s_role = !strcmp(v, "host") ? 1 : !strcmp(v, "cliente") ? 2 : 0;
        else if (!strcmp(k, "host"))
            strncpy(host, v, sizeof(host) - 1);
        else if (!strcmp(k, "porta"))
            s_port = (unsigned short)atoi(v);
        else if (!strcmp(k, "jogadores"))
            s_players = (unsigned)atoi(v);
        else if (!strcmp(k, "atraso"))
            s_delay = (unsigned)atoi(v);
    }
    fclose(f);
    if (s_players < 2 || s_players > kMaxPlayers)
        s_players = 2;
    if (s_delay < 1 || s_delay > 12)
        s_delay = 4;
    if (s_role == 2)
    {
        unsigned a, b, c, d;
        memset(&s_hostAddr, 0, sizeof(s_hostAddr));
        if (sscanf(host, "%u.%u.%u.%u", &a, &b, &c, &d) != 4)
        {
            s_discover = true;  // sem IP (ou host=procurar): procura sozinho
            a = b = c = d = 0;
        }
        s_hostAddr.sin_family = AF_INET;
        s_hostAddr.sin_port = htons(s_port);
        s_hostAddr.sin_addr.s_net = (unsigned char)a;
        s_hostAddr.sin_addr.s_host = (unsigned char)b;
        s_hostAddr.sin_addr.s_lh = (unsigned char)c;
        s_hostAddr.sin_addr.s_impno = (unsigned char)d;
    }
    if (s_role && !open_socket(s_port))  // host e cliente na mesma porta fixa (o cliente a manda no pedido de entrada)
    {
        xe_log("[net] rede indisponivel; online desligado");
        s_role = 0;
        return;
    }
    if (s_role == 1)
        xe_log("[net] host na porta %u, esperando %u jogador(es), atraso %u quadros", (unsigned)s_port, s_players - 1,
               s_delay);
    else if (s_role == 2 && s_discover)
        xe_log("[net] cliente: procurando o host na rede de casa (porta %u)", (unsigned)s_port);
    else if (s_role == 2)
        xe_log("[net] cliente: conectando ao host %s:%u", host, (unsigned)s_port);
}

void read_local(unsigned char* out)
{
    unsigned short b = 0;
    signed char sx = 0, sy = 0, cx = 0, cy = 0;
    unsigned char tl = 0, tr = 0;
    xe_input_read(0, &b, &sx, &sy, &cx, &cy, &tl, &tr);  // o controle 1 deste console é o jogador dele
    out[0] = (unsigned char)(b >> 8);
    out[1] = (unsigned char)b;
    out[2] = (unsigned char)sx;
    out[3] = (unsigned char)sy;
    out[4] = (unsigned char)cx;
    out[5] = (unsigned char)cy;
    out[6] = tl;
    out[7] = tr;
}
}  // namespace

extern "C" {

int xe_net_active(void)
{
    if (s_role < 0)
        read_config();
    return s_role > 0;
}

// Antes do quadro `frame` do jogo (VIWaitForRetrace, thread do jogo): grava os botões locais para frame+atraso e espera
// o conjunto completo de `frame`. No primeiro quadro, o host espera todos entrarem e o cliente espera a vaga.
void xe_net_frame(unsigned frame)
{
    if (!xe_net_active())
        return;
    DWORD last = GetTickCount(), lastLog = last;
    if (frame == 1)
    {
        DWORD bSince = 0;
        for (;;)
        {
            // segurar B no controle 1 por 1 s: desiste do online e o jogo segue normal (com cartão)
            unsigned short pb = 0;
            signed char t0, t1, t2, t3;
            unsigned char t4, t5;
            xe_input_read(0, &pb, &t0, &t1, &t2, &t3, &t4, &t5);
            if (pb & 0x0200)
            {
                if (!bSince)
                    bSince = GetTickCount() | 1;
                else if (GetTickCount() - bSince >= 1000)
                {
                    xe_log("[net] B segurado na espera: online desligado, jogo normal");
                    s_role = 0;
                    return;
                }
            }
            else
                bSince = 0;
            receive();
            unsigned joined = 1;
            for (unsigned p = 1; p < s_players; p++)
                joined += s_peerOk[p] ? 1u : 0u;
            if (s_role == 1 && joined >= s_players)
                break;
            if (s_role == 2 && s_mySlot != 0)
                break;
            const DWORD now = GetTickCount();
            if (s_role == 2 && now - last >= 500)
            {
                unsigned char h[kHeader + 2];
                header(h, T_HELLO, 0, 0, 0);
                h[kHeader] = (unsigned char)(s_port >> 8);
                h[kHeader + 1] = (unsigned char)s_port;
                if (!s_discover)
                    send_to(s_hostAddr, h, sizeof(h));
                else
                {
                    // a rede deste console (o IP chega do DHCP; até lá, nada a fazer)
                    XNADDR me;
                    memset(&me, 0, sizeof(me));
                    if (s_xnAddr)
                        s_xnAddr(s_xnc, &me);
                    const unsigned char* ip = (const unsigned char*)&me.ina;
                    if (ip[0])
                        for (unsigned i = 1; i < 255; i++)
                            if (i != ip[3])
                            {
                                sockaddr_in t = s_hostAddr;
                                t.sin_family = AF_INET;
                                t.sin_port = htons(s_port);
                                t.sin_addr.s_net = ip[0];
                                t.sin_addr.s_host = ip[1];
                                t.sin_addr.s_lh = ip[2];
                                t.sin_addr.s_impno = (unsigned char)i;
                                send_to(t, h, sizeof(h));
                            }
                }
                last = now;
            }
            if (now - lastLog >= 5000)
            {
                XNADDR me;
                memset(&me, 0, sizeof(me));
                if (s_xnAddr)
                    s_xnAddr(s_xnc, &me);
                const unsigned char* ip = (const unsigned char*)&me.ina;
                xe_log(s_role == 1 ? "[net] esperando jogadores (%u de %u); IP deste console %u.%u.%u.%u; pacotes recebidos %u "
                                     "(outros %u, erros %u, ultimo erro %d)"
                                   : "[net] esperando o host (%u de %u); IP deste console %u.%u.%u.%u; pacotes recebidos %u "
                                     "(outros %u, erros %u, ultimo erro %d)",
                       joined, s_players, ip[0], ip[1], ip[2], ip[3], s_rxAll, s_rxOther, s_rxErr, s_rxLastErr);
                lastLog = now;
            }
            xe_irq_run();
            Sleep(2);
        }
    }
    // os botões deste console vão para o quadro frame+atraso
    unsigned char mine[kPadBytes];
    read_local(mine);
    store_input(frame + s_delay, s_mySlot, mine);
    s_lastLocal = frame + s_delay;
    if (s_role == 2)
        send_inputs();
    last = lastLog = GetTickCount();
    for (;;)
    {
        receive();
        bool ready;
        if (s_role == 1)
        {
            ready = true;
            for (unsigned p = 0; p < s_players && ready; p++)
                ready = (p > 0 && s_gone[p]) || have_input(frame, p);
            if (ready)
            {
                for (unsigned p = 0; p < kMaxPlayers; p++)
                    if (p >= s_players || frame <= s_delay || (p > 0 && s_gone[p] && !have_input(frame, p)))
                        memset(s_pad[slot(frame)][p], 0, kPadBytes);
                s_frameDone[slot(frame)] = true;
                s_frameDoneAt[slot(frame)] = frame;
                s_lastDone = frame;
                for (unsigned p = 1; p < s_players; p++)
                    send_frames_to(s_peer[p]);
            }
        }
        else
        {
            ready = frame <= s_delay || (s_frameDone[slot(frame)] && s_frameDoneAt[slot(frame)] == frame);
            if (!ready && s_gone[0])  // sem host: segue com os próprios botões, os outros soltos
            {
                for (unsigned p = 0; p < kMaxPlayers; p++)
                    if (p != s_mySlot || !have_input(frame, p))
                        memset(s_pad[slot(frame)][p], 0, kPadBytes);
                s_frameDone[slot(frame)] = true;
                s_frameDoneAt[slot(frame)] = frame;
                ready = true;
            }
            if (ready && frame > s_lastDone)
                s_lastDone = frame;
        }
        if (ready)
            break;
        const DWORD now = GetTickCount();
        if (now - last >= 16)  // reenvio enquanto espera (pacote perdido)
        {
            if (s_role == 1)
                for (unsigned p = 1; p < s_players; p++)
                    send_frames_to(s_peer[p]);
            else
                send_inputs();
            last = now;
        }
        for (unsigned p = 0; p < s_players; p++)  // quem sumiu
            if (!s_gone[p] && ((s_role == 1 && p > 0 && s_peerOk[p]) || (s_role == 2 && p == 0)) &&
                now - s_lastSeen[p] >= kGoneMs)
            {
                s_gone[p] = true;
                xe_log("[net] quadro %u: jogador %u sem resposta ha %u s; o jogo segue sem ele", frame, p + 1,
                       (unsigned)(kGoneMs / 1000));
            }
        if (now - lastLog >= 2000)
        {
            xe_log("[net] quadro %u: esperando %s", frame, s_role == 1 ? "os botoes dos jogadores" : "o host");
            lastLog = now;
        }
        xe_irq_run();
        Sleep(1);
    }
}

// Os botões do jogador `port` no quadro `frame` (8 bytes, ver read_local). 0 se a porta não tem jogador.
int xe_net_pad(unsigned frame, int port, unsigned short* b, signed char* sx, signed char* sy, signed char* cx,
               signed char* cy, unsigned char* tl, unsigned char* tr)
{
    if (port < 0 || (unsigned)port >= s_players)
        return 0;
    const unsigned char* p = s_pad[slot(frame)][port];
    *b = (unsigned short)(p[0] << 8 | p[1]);
    *sx = (signed char)p[2];
    *sy = (signed char)p[3];
    *cx = (signed char)p[4];
    *cy = (signed char)p[5];
    *tl = p[6];
    *tr = p[7];
    return 1;
}

}  // extern "C"
