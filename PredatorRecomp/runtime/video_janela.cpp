// Janela das opcoes de video durante o jogo (F2; input.cpp). As mesmas opcoes do launcher (aba VIDEO) que podem mudar
// com o jogo rodando: cada mudanca vale na hora e vai para o opcoes.ini (no modo de teste nao grava). Tamanho da janela,
// formato da imagem e tela cheia (Alt+Enter) ficam no launcher.
// Como mudam: resolucao interna, FSR, MSAA e sombras refazem as imagens do desenho no fim do quadro (xdraw::PedirNovaEscala);
// antisserrilhado recompila no proximo quadro (xdraw::RecarregarSuavizacao); nitidez do FSR, filtro de textura,
// oclusao de ambiente, FPS e sincronia vertical sao lidos a cada quadro; distancia e detalhe de longe pelo fio de
// graficos_extra.cpp (250 ms).
// Roda na sua propria thread com o seu laco de mensagens, como a janela dos controles (controles_janela.cpp).
// O botao AUDIO abre a janela de audio (dispositivos e volumes; audio_janela.cpp).
// O botao TRAPACAS abre a janela das trapacas (as mesmas da aba TRAPACAS do launcher, trapacas.cpp): cada caixa vale
// na hora (trapacas.cpp le as opcoes a cada quadro) e vai para o opcoes.ini.
#include "idioma.h"
#include "controles.h"
#include "guest.h"
#include "opcoes.h"
#include "desempenho.h"
#include "tema.h"
#include "xenos_draw.h"
#include <windows.h>
#include <commctrl.h>
#include <algorithm>
#include <atomic>
#include <initializer_list>
#include <mutex>
#include <thread>

HWND GetGameWindow();   // gpu.cpp
void TrapacasAbrirJanela();   // abaixo
void DesempenhoAbrirJanela();   // abaixo (botao DESEMPENHO)

namespace
{
    enum : int
    {
        ID_ESCALA = 100, ID_FSR, ID_NITIDEZ, ID_AA, ID_MSAA, ID_SMAA, ID_SOMBRAS, ID_FILTRO, ID_DISTANCIA, ID_DETALHE, ID_AO, ID_FPS,
        ID_VSYNC = 120, ID_DICA = 121, ID_FECHAR = 122, ID_TRAPACAS = 123, ID_HDR = 124, ID_FALSO = 125, ID_MOSTRARFPS = 126,
        ID_FOV = 127, ID_FOV_VALOR = 128,   // campo de visao: barra na linha depois das listas (fov.cpp le a cada quadro)
        ID_MIRA = 129, ID_MIRA_VALOR = 130,   // tamanho da mira: barra na linha seguinte (mira.cpp le a cada atualizacao do HUD)
        ID_AUDIO = 131,                       // botao AUDIO: abre a janela de audio (audio_janela.cpp)
        ID_SAVESTATE = 132,                   // botao SAVE STATE: abre a janela do save state (abaixo; save_state.cpp)
        ID_DESEMPENHO = 133,                  // botao DESEMPENHO: as mudancas de desempenho da 1.0.1 (abaixo; desempenho.h)
    };
    constexpr int N_LISTAS = ID_FPS - ID_ESCALA + 1;
    constexpr int LARGURA = 660, Y0 = 44, PASSO = 32;

    std::atomic<HWND> g_janela{ nullptr };
    std::mutex g_abrir;
    HFONT g_fonte = nullptr;
    float g_escala = 1.0f;
    bool g_vsync = false;
    bool g_hdr = false;
    bool g_falso = false;        // HDR falso (render.cpp)
    bool g_mostrarFps = false;   // contador de FPS e ms na tela (render.cpp)

    int S(int v) { return (int)(v * g_escala + 0.5f); }

    HWND Criar(HWND pai, const wchar_t* classe, const wchar_t* texto, DWORD estilo, int x, int y, int w, int h, int id)
    {
        if (id == ID_VSYNC || id == ID_HDR || id == ID_FALSO || id == ID_MOSTRARFPS || id == ID_FECHAR || id == ID_TRAPACAS || id == ID_AUDIO || id == ID_SAVESTATE || id == ID_DESEMPENHO) estilo |= BS_OWNERDRAW;
        HWND c = CreateWindowExW(0, classe, texto, WS_CHILD | WS_VISIBLE | estilo, S(x), S(y), S(w), S(h), pai,
                                 (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
        SendMessageW(c, WM_SETFONT, (WPARAM)g_fonte, TRUE);
        if (!wcscmp(classe, WC_COMBOBOXW)) tema::ListaEscura(c);
        if (id == ID_FECHAR || id == ID_TRAPACAS || id == ID_AUDIO || id == ID_SAVESTATE || id == ID_DESEMPENHO) tema::AcompanharMouse(c);
        return c;
    }

    // rotulo + lista na linha i (os textos sao os mesmos do launcher: as traducoes ja existem)
    void Lista(HWND j, int id, const wchar_t* rotulo, std::initializer_list<const wchar_t*> itens, int sel)
    {
        const int y = Y0 + (id - ID_ESCALA) * PASSO;
        Criar(j, L"STATIC", rotulo, 0, 16, y + 4, 200, 20, -1);
        HWND cb = Criar(j, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 220, y, LARGURA - 236, 300, id);
        for (const wchar_t* t : itens) SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)t);
        SendMessageW(cb, CB_SETCURSEL, sel, 0);
    }

    void Habilitar(HWND j)
    {
        const bool fsr = OpcoesAtuais().fsr > 0;
        EnableWindow(GetDlgItem(j, ID_ESCALA), !fsr);
        EnableWindow(GetDlgItem(j, ID_NITIDEZ), fsr);
    }

    void Gravar()
    {
        if (OpcoesAtuais().modoTeste) Log("[video] modo teste: opcoes.ini nao foi gravado");
        else OpcoesSalvar();
    }

    // uma lista mudou: aplica e grava
    void Mudou(HWND j, int id)
    {
        Opcoes& o = OpcoesAtuais();
        const int v = std::max(0, (int)SendDlgItemMessageW(j, id, CB_GETCURSEL, 0, 0));
        switch (id)
        {
        case ID_ESCALA: o.escala = v; xdraw::PedirNovaEscala(); break;
        case ID_FSR: o.fsr = FsrDaLista(v); xdraw::PedirNovaEscala(); Habilitar(j); break;
        case ID_NITIDEZ: o.fsrNitidez = v; break;
        case ID_AA: o.antisserrilhado = v; xdraw::RecarregarSuavizacao(); break;
        case ID_MSAA: o.msaa = v; xdraw::PedirNovaEscala(); break;   // refaz as superficies da tela no fim do quadro
        case ID_SMAA: o.smaa = v; break;   // xenos_draw le a cada quadro
        case ID_SOMBRAS: o.sombras = v; xdraw::PedirNovaEscala(); break;
        case ID_FILTRO: o.filtroTextura = v; break;
        case ID_DISTANCIA: o.distancia = v - 2; break;   // listas com os niveis menores no topo (como no launcher)
        case ID_DETALHE: o.detalhe = v - 2; break;
        case ID_AO: o.ao = v; break;
        case ID_FPS: o.fps = FpsLista(v); break;   // lista 30, 45, 60
        default: return;
        }
        Log("[video] janela F2: opcao %d = %d", id - ID_ESCALA, v);
        Gravar();
    }

    void TextoFov(HWND j, int extra)
    {
        wchar_t t[32];
        if (extra > 0) swprintf(t, 32, L"%d° (+%d)", 95 + extra, extra);
        else swprintf(t, 32, L"95°");
        SetDlgItemTextW(j, ID_FOV_VALOR, t);
    }

    void TextoMira(HWND j, int pct)
    {
        wchar_t t[32];
        swprintf(t, 32, L"%d%%", pct);
        SetDlgItemTextW(j, ID_MIRA_VALOR, t);
    }

    void Montar(HWND j)
    {
        const Opcoes& o = OpcoesAtuais();
        Lista(j, ID_ESCALA, TR(L"Resolução interna:", L"Internal resolution:"),
              { TR(L"1x - 1280 × 720 (mais leve)", L"1x - 1280 × 720 (lightest)"), TR(L"1,5x - 1920 × 1080", L"1.5x - 1920 × 1080"),
                TR(L"2x - 2560 × 1440 (mais nítido, mais pesado)", L"2x - 2560 × 1440 (sharper, heavier)"),
                TR(L"3x - 3840 × 2160 / 4K", L"3x - 3840 × 2160 / 4K") }, std::clamp(o.escala, 0, 3));
        Lista(j, ID_FSR, TR(L"Upscale AMD FSR 1:", L"AMD FSR 1 upscaling:"),
              { TR(L"Desligado", L"Off"), TR(L"Ultra qualidade (desenha em 1x: 1280 × 720, mais nítido)", L"Ultra quality (draws at 1x: 1280 × 720, sharpest)"),
                TR(L"Qualidade (desenha em 0,75x: 960 × 540)", L"Quality (draws at 0.75x: 960 × 540)"),
                TR(L"Equilibrado (desenha em 0,5x: 640 × 360)", L"Balanced (draws at 0.5x: 640 × 360)"),
                TR(L"Desempenho (0,5x, ampliação simples, mais leve)", L"Performance (0.5x, simple upscaling, lightest)") }, ListaDoFsr(o.fsr));
        Lista(j, ID_NITIDEZ, TR(L"Nitidez do FSR:", L"FSR sharpness:"),
              { TR(L"Desligada", L"Off"), TR(L"Baixa", L"Low"), TR(L"Média", L"Medium"), TR(L"Alta", L"High"), TR(L"Máxima", L"Maximum") },
              std::clamp(o.fsrNitidez, 0, 4));
        Lista(j, ID_AA, TR(L"Antisserrilhado (FXAA):", L"Anti-aliasing (FXAA):"),
              { TR(L"Desligado", L"Off"), TR(L"1 - leve", L"1 - light"), TR(L"2 - médio", L"2 - medium"), TR(L"3 - forte (bordas mais lisas)", L"3 - strong (smoother edges)") },
              std::clamp(o.antisserrilhado, 0, 3));
        Lista(j, ID_MSAA, TR(L"Antisserrilhado MSAA:", L"MSAA anti-aliasing:"),
              { TR(L"Desligado", L"Off"), L"2x", L"4x", TR(L"8x (mais pesado)", L"8x (heavier)") }, std::clamp(o.msaa, 0, 3));
        Lista(j, ID_SMAA, TR(L"Antisserrilhado SMAA:", L"SMAA anti-aliasing:"),
              { TR(L"Desligado", L"Off"), TR(L"Baixo", L"Low"), TR(L"Médio", L"Medium"), TR(L"Alto", L"High"), TR(L"Ultra (mais pesado)", L"Ultra (heavier)") },
              std::clamp(o.smaa, 0, 4));
        Lista(j, ID_SOMBRAS, TR(L"Sombras:", L"Shadows:"),
              { L"Normal", TR(L"Alta (bordas mais definidas)", L"High (sharper edges)"), TR(L"Muito alta (mais pesada)", L"Very high (heavier)") },
              std::clamp(o.sombras, 0, 2));
        Lista(j, ID_FILTRO, TR(L"Filtro de textura:", L"Texture filtering:"),
              { TR(L"Original", L"Original"), TR(L"Anisotrópico 2x", L"Anisotropic 2x"), TR(L"Anisotrópico 4x", L"Anisotropic 4x"),
                TR(L"Anisotrópico 8x", L"Anisotropic 8x"), TR(L"Anisotrópico 16x (chão nítido de longe)", L"Anisotropic 16x (sharp ground at a distance)") },
              std::clamp(o.filtroTextura, 0, 4));
        Lista(j, ID_DISTANCIA, TR(L"Distância de visão:", L"Draw distance:"),
              { TR(L"Mínima (0,5x, mais leve)", L"Shortest (0.5x, lighter)"), TR(L"Curta (0,75x)", L"Short (0.75x)"),
                TR(L"Original", L"Original"), TR(L"Longe (1,5x)", L"Far (1.5x)"), TR(L"Muito longe (2x)", L"Very far (2x)"),
                TR(L"Máxima (3x, mais pesada)", L"Maximum (3x, heavier)") }, std::clamp(o.distancia, -2, 3) + 2);
        Lista(j, ID_DETALHE, TR(L"Detalhe de longe:", L"Detail at a distance:"),
              { TR(L"Mínimo (0,5x, mais leve)", L"Lowest (0.5x, lighter)"), TR(L"Baixo (0,75x)", L"Low (0.75x)"),
                TR(L"Original", L"Original"), TR(L"Alto (1,5x)", L"High (1.5x)"), TR(L"Muito alto (2x)", L"Very high (2x)"),
                TR(L"Máximo (3x, mais pesado)", L"Maximum (3x, heavier)") }, std::clamp(o.detalhe, -2, 3) + 2);
        Lista(j, ID_AO, TR(L"Oclusão de ambiente:", L"Ambient occlusion:"),
              { TR(L"Desligada (original)", L"Off (original)"), TR(L"Leve", L"Light"), TR(L"Média", L"Medium"),
                TR(L"Forte (cantos bem marcados)", L"Strong (well-marked corners)") }, std::clamp(o.ao, 0, 3));
        Lista(j, ID_FPS, TR(L"Quadros por segundo:", L"Frames per second:"),
              { TR(L"30 FPS (como o jogo original)", L"30 FPS (like the original game)"), TR(L"45 FPS (meio-termo)", L"45 FPS (in between)"),
                TR(L"60 FPS (mais fluido, pesa o dobro)", L"60 FPS (smoother, twice the load)") }, FpsLista(std::clamp(o.fps, 0, 2)));
        {
            const int yf = Y0 + N_LISTAS * PASSO;
            Criar(j, L"STATIC", TR(L"Campo de visão (FOV):", L"Field of view (FOV):"), 0, 16, yf + 4, 200, 20, -1);
            HWND b = Criar(j, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 212, yf - 3, LARGURA - 236 - 74, 32, ID_FOV);
            SendMessageW(b, TBM_SETRANGE, FALSE, MAKELPARAM(0, FOV_MAX));
            SendMessageW(b, TBM_SETLINESIZE, 0, 1);
            SendMessageW(b, TBM_SETPAGESIZE, 0, 5);
            SendMessageW(b, TBM_SETPOS, TRUE, std::clamp(o.fov, 0, FOV_MAX));
            tema::BarraEscura(b);
            Criar(j, L"STATIC", L"", SS_LEFT, LARGURA - 16 - 76, yf + 4, 76, 20, ID_FOV_VALOR);
            TextoFov(j, std::clamp(o.fov, 0, FOV_MAX));
        }
        {
            const int yf = Y0 + (N_LISTAS + 1) * PASSO;
            Criar(j, L"STATIC", TR(L"Tamanho da mira:", L"Crosshair size:"), 0, 16, yf + 4, 200, 20, -1);
            HWND b = Criar(j, TRACKBAR_CLASSW, L"", TBS_HORZ | TBS_NOTICKS | WS_TABSTOP, 212, yf - 3, LARGURA - 236 - 74, 32, ID_MIRA);
            SendMessageW(b, TBM_SETRANGE, FALSE, MAKELPARAM(MIRA_MIN, MIRA_MAX));
            SendMessageW(b, TBM_SETLINESIZE, 0, 5);
            SendMessageW(b, TBM_SETPAGESIZE, 0, 25);
            SendMessageW(b, TBM_SETPOS, TRUE, std::clamp(o.mira, MIRA_MIN, MIRA_MAX));
            tema::BarraEscura(b);
            Criar(j, L"STATIC", L"", SS_LEFT, LARGURA - 16 - 76, yf + 4, 76, 20, ID_MIRA_VALOR);
            TextoMira(j, std::clamp(o.mira, MIRA_MIN, MIRA_MAX));
        }
        const int y = Y0 + (N_LISTAS + 2) * PASSO;
        g_vsync = o.vsync;
        Criar(j, L"BUTTON", TR(L"Sincronia vertical (evita \"rasgos\" na imagem, pode baixar o FPS)", L"Vertical sync (avoids image \"tearing\", may lower the FPS)"),
              WS_TABSTOP, 16, y + 4, LARGURA - 32, 24, ID_VSYNC);
        g_hdr = o.autoHdr;
        Criar(j, L"BUTTON", TR(L"Auto HDR (realces mais brilhantes; precisa do HDR ligado no Windows)", L"Auto HDR (brighter highlights; needs HDR turned on in Windows)"),
              WS_TABSTOP, 16, y + 32, LARGURA - 32, 24, ID_HDR);
        g_falso = o.hdrFalso;
        Criar(j, L"BUTTON", TR(L"HDR falso (mais contraste e cor em monitor comum, sem HDR)", L"Fake HDR (more contrast and color on a regular monitor, no HDR)"),
              WS_TABSTOP, 16, y + 60, LARGURA - 32, 24, ID_FALSO);
        g_mostrarFps = o.mostrarFps;
        Criar(j, L"BUTTON", TR(L"Mostrar FPS e ms no canto da tela", L"Show FPS and ms in the corner of the screen"),
              WS_TABSTOP, 16, y + 88, LARGURA - 32, 24, ID_MOSTRARFPS);
        Criar(j, L"STATIC", TR(L"As mudanças valem na hora e ficam gravadas no opcoes.ini. Tamanho da janela, formato da imagem e"
                               L" tela cheia (Alt+Enter) ficam no launcher.",
                               L"Changes apply right away and are saved in opcoes.ini. Window size, aspect ratio and full screen"
                               L" (Alt+Enter) stay in the launcher."), SS_LEFT, 16, y + 124, LARGURA - 32, 40, ID_DICA);
        Criar(j, L"BUTTON", TR(L"TRAPAÇAS", L"CHEATS"), WS_TABSTOP, 16, y + 176, 150, 36, ID_TRAPACAS);
        Criar(j, L"BUTTON", TR(L"ÁUDIO", L"AUDIO"), WS_TABSTOP, 16 + 150 + 10, y + 176, 150, 36, ID_AUDIO);
#ifndef PREDATOR_EDITOR   // save state so no jogo (save_state.cpp)
        Criar(j, L"BUTTON", L"SAVE STATE", WS_TABSTOP, 16 + 2 * (150 + 10), y + 176, 150, 36, ID_SAVESTATE);
#endif
        Criar(j, L"BUTTON", TR(L"DESEMPENHO", L"PERFORMANCE"), WS_TABSTOP, 16, y + 222, 150, 36, ID_DESEMPENHO);
        Criar(j, L"BUTTON", TR(L"FECHAR", L"CLOSE"), WS_TABSTOP, LARGURA - 16 - 140, y + 176, 140, 36, ID_FECHAR);
        Habilitar(j);
    }

    LRESULT CALLBACK Proc(HWND j, UINT msg, WPARAM wp, LPARAM lp)
    {
        switch (msg)
        {
        case WM_CREATE: Montar(j); return 0;
        case WM_COMMAND:
        {
            const int id = LOWORD(wp);
            if (id >= ID_ESCALA && id <= ID_FPS && HIWORD(wp) == CBN_SELCHANGE) { Mudou(j, id); return 0; }
            if (id == ID_VSYNC && (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED))
            {
                g_vsync = !g_vsync;
                OpcoesAtuais().vsync = g_vsync;
                InvalidateRect((HWND)lp, nullptr, FALSE);
                Log("[video] janela F2: sincronia vertical = %d", g_vsync ? 1 : 0);
                Gravar();
                return 0;
            }
            if (id == ID_HDR && (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED))
            {
                g_hdr = !g_hdr;
                OpcoesAtuais().autoHdr = g_hdr;   // render.cpp troca a saida no proximo quadro (fica SDR se o monitor nao tiver HDR)
                InvalidateRect((HWND)lp, nullptr, FALSE);
                Log("[video] janela F2: auto HDR = %d", g_hdr ? 1 : 0);
                Gravar();
                return 0;
            }
            if ((id == ID_FALSO || id == ID_MOSTRARFPS) && (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED))
            {
                bool& v = id == ID_FALSO ? g_falso : g_mostrarFps;
                v = !v;
                (id == ID_FALSO ? OpcoesAtuais().hdrFalso : OpcoesAtuais().mostrarFps) = v;   // render.cpp le a cada quadro
                InvalidateRect((HWND)lp, nullptr, FALSE);
                Log("[video] janela F2: %s = %d", id == ID_FALSO ? "HDR falso" : "mostrar FPS", v ? 1 : 0);
                Gravar();
                return 0;
            }
            if (id == ID_TRAPACAS && (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED)) { TrapacasAbrirJanela(); return 0; }
            if (id == ID_AUDIO && (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED)) { AudioAbrirJanela(); return 0; }
            if (id == ID_SAVESTATE && (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED)) { SaveStateAbrirJanela(); return 0; }
            if (id == ID_DESEMPENHO && (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED)) { DesempenhoAbrirJanela(); return 0; }
            if (id == ID_FECHAR || id == IDCANCEL || id == IDOK) { DestroyWindow(j); return 0; }
            break;
        }
        case WM_CTLCOLORSTATIC:
            return tema::CorTexto((HDC)wp, GetDlgCtrlID((HWND)lp) == ID_DICA ? tema::TEXTO_FRACO : tema::TEXTO);
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX:
            return tema::CorCampo((HDC)wp);
        case WM_DRAWITEM:
        {
            auto* d = (const DRAWITEMSTRUCT*)lp;
            if (d->CtlID == ID_VSYNC) tema::DesenharCaixa(d, g_vsync, g_fonte);
            else if (d->CtlID == ID_HDR) tema::DesenharCaixa(d, g_hdr, g_fonte);
            else if (d->CtlID == ID_FALSO) tema::DesenharCaixa(d, g_falso, g_fonte);
            else if (d->CtlID == ID_MOSTRARFPS) tema::DesenharCaixa(d, g_mostrarFps, g_fonte);
            else tema::DesenharBotao(d, false, tema::FonteBotao());
            return TRUE;
        }
        case WM_LBUTTONDOWN: SetFocus(j); return 0;
        case WM_CTLCOLORBTN: return (LRESULT)tema::PincelFundo();   // fundo dos botoes desenhados aqui (era branco ao voltar de fora da tela)
        case WM_ERASEBKGND: return 1;
        case WM_PAINT:
        {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(j, &ps);
            RECT r; GetClientRect(j, &r);
            HDC mem = CreateCompatibleDC(dc);
            HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
            HGDIOBJ antes = SelectObject(mem, bmp);
            FillRect(mem, &r, tema::PincelFundo());
            tema::Secao(mem, S(16), S(12), r.right - S(16), TR(L"VÍDEO", L"VIDEO"));
            BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
            SelectObject(mem, antes);
            DeleteObject(bmp); DeleteDC(mem);
            EndPaint(j, &ps);
            return 0;
        }
        case WM_HSCROLL:   // barra do campo de visao: vale na hora; grava ao soltar
            if ((HWND)lp == GetDlgItem(j, ID_FOV))
            {
                const int v = std::clamp((int)SendMessageW((HWND)lp, TBM_GETPOS, 0, 0), 0, FOV_MAX);
                if (v != OpcoesAtuais().fov) { OpcoesAtuais().fov = v; TextoFov(j, v); }
                if (LOWORD(wp) == TB_ENDTRACK) { Log("[video] janela F2: campo de visao = +%d", v); Gravar(); }
                return 0;
            }
            if ((HWND)lp == GetDlgItem(j, ID_MIRA))   // tamanho da mira: vale na proxima atualizacao do HUD
            {
                const int v = std::clamp((int)SendMessageW((HWND)lp, TBM_GETPOS, 0, 0), MIRA_MIN, MIRA_MAX);
                if (v != OpcoesAtuais().mira) { OpcoesAtuais().mira = v; TextoMira(j, v); }
                if (LOWORD(wp) == TB_ENDTRACK) { Log("[video] janela F2: tamanho da mira = %d%%", v); Gravar(); }
                return 0;
            }
            break;
        case WM_NOTIFY:
            if (auto* n = (const NMHDR*)lp; (n->idFrom == ID_FOV || n->idFrom == ID_MIRA) && n->code == NM_CUSTOMDRAW) return tema::DesenharBarra(n);
            break;
        case WM_CLOSE: DestroyWindow(j); return 0;
        case WM_DESTROY:
            g_janela = nullptr;
            if (HWND jogo = GetGameWindow()) SetForegroundWindow(jogo);   // volta para o jogo (o mouse e preso de novo)
            PostQuitMessage(0);
            return 0;
        }
        return DefWindowProcW(j, msg, wp, lp);
    }

    void Rodar()
    {
        INITCOMMONCONTROLSEX icc{ sizeof(icc), ICC_STANDARD_CLASSES | ICC_BAR_CLASSES };   // BAR: a barra do campo de visao
        InitCommonControlsEx(&icc);
        HDC dc = GetDC(nullptr);
        g_escala = GetDeviceCaps(dc, LOGPIXELSY) / 96.0f;
        ReleaseDC(nullptr, dc);
        tema::Iniciar(g_escala);
        if (!g_fonte) g_fonte = CreateFontW(-S(14), 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
        static bool registrada = false;
        if (!registrada)
        {
            WNDCLASSW wc{};
            wc.lpfnWndProc = Proc;
            wc.hInstance = GetModuleHandleW(nullptr);
            wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
            wc.hbrBackground = tema::PincelFundo();
            wc.lpszClassName = L"PredatorVideo";
            RegisterClassW(&wc);
            registrada = true;
        }
        // tamanho da area de dentro: as 10 listas, a caixa da sincronia, a dica e o botao
        RECT area{ 0, 0, S(LARGURA), S(Y0 + (N_LISTAS + 2) * PASSO + 222 + 36 + 16) };   // + as linhas do campo de visao e da mira e a 2a fila de botoes
        const DWORD estilo = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
        AdjustWindowRect(&area, estilo, FALSE);
        HWND j = CreateWindowExW(WS_EX_TOPMOST, L"PredatorVideo", TR(L"Opções - Far Cry Instincts Predator", L"Options - Far Cry Instincts Predator"),
                                 estilo, CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left, area.bottom - area.top,
                                 nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (!j) { Log("[video] a janela de opcoes de video nao abriu (erro %lu)", GetLastError()); return; }
        Log("[video] janela de opcoes de video aberta (F2)");
        g_janela = j;
        AplicarIcone(j);
        tema::TituloEscuro(j);
        RECT r; GetWindowRect(j, &r);
        const int w = r.right - r.left, h = r.bottom - r.top;
        SetWindowPos(j, nullptr, (GetSystemMetrics(SM_CXSCREEN) - w) / 2, std::max(0, (GetSystemMetrics(SM_CYSCREEN) - h) / 2), 0, 0,
                     SWP_NOSIZE | SWP_NOZORDER);
        ShowWindow(j, SW_SHOW);
        SetForegroundWindow(j);
        MSG m;
        while (GetMessageW(&m, nullptr, 0, 0) > 0)
        {
            if (IsDialogMessageW(j, &m)) continue;   // Tab entre os campos, Esc = fechar
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
    }
}

void VideoAbrirJanela()
{
    std::lock_guard lock(g_abrir);
    if (HWND j = g_janela) { ShowWindow(j, SW_RESTORE); SetForegroundWindow(j); return; }
    std::thread(Rodar).detach();
}

// ------------------------------------------------------------------ janela das trapacas (botao TRAPACAS da janela F2)
namespace
{
    namespace trap
    {
        enum : int { ID_CAIXA = 200, ID_DESC = 210, ID_AVISO = 220, ID_FECHAR_T = 221, ID_PERFIL_T = 222 };   // 200..205 caixas, 210..215 descricoes
        constexpr int LARG = 780, Y0T = 92, PASSO_T = 66;
        std::atomic<HWND> g_janelaT{ nullptr };
        bool g_marca[6] = {};

        bool* Opcao(int i)
        {
            Opcoes& o = OpcoesAtuais();
            bool* v[] = { &o.trapacaMunicao, &o.trapacaAdrenalina, &o.trapacaFeral, &o.trapacaFases, &o.trapacaMapas, &o.trapacaInvencivel };
            return v[i];
        }

        HWND CriarT(HWND pai, const wchar_t* classe, const wchar_t* texto, DWORD estilo, int x, int y, int w, int h, int id)
        {
            if (!wcscmp(classe, L"BUTTON")) estilo |= BS_OWNERDRAW;
            HWND c = CreateWindowExW(0, classe, texto, WS_CHILD | WS_VISIBLE | estilo, S(x), S(y), S(w), S(h), pai,
                                     (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)g_fonte, TRUE);
            if (id == ID_FECHAR_T) tema::AcompanharMouse(c);
            return c;
        }

        void Montar(HWND j)
        {
            // os mesmos textos da aba TRAPACAS do launcher (as traducoes ja existem)
            struct { const wchar_t* nome; const wchar_t* desc; } t[] = {
                { TR(L"Munição infinita (código UnleashHell)", L"Infinite ammo (code UnleashHell)"),
                  TR(L"As armas não gastam munição: atire à vontade sem recarregar o estoque.", L"Weapons use no ammo: shoot as much as you like without running out.") },
                { TR(L"Adrenalina infinita (código Bloodlust)", L"Infinite adrenaline (code Bloodlust)"),
                  TR(L"A barra de adrenalina fica sempre cheia para usar os poderes ferais.", L"The adrenaline bar is always full for the feral abilities.") },
                { TR(L"Todos os poderes ferais (código FeralAttack)", L"All feral abilities (code FeralAttack)"),
                  TR(L"Libera todos os poderes ferais (visões, faro, atletismo, regeneração, ataque) desde o começo.", L"Unlocks all feral abilities (visions, smell, athletics, regeneration, attack) from the start.") },
                { TR(L"Todas as fases (código GiveMeItAll)", L"All levels (code GiveMeItAll)"),
                  TR(L"Libera todas as fases do modo história. Fica gravado no perfil: depois de ligada, não dá para desligar.", L"Unlocks every story level. It is stored in the profile: once on, it cannot be turned off.") },
                { TR(L"Todos os mapas (código GiveMeTheMaps)", L"All maps (code GiveMeTheMaps)"),
                  TR(L"Libera todos os mapas. Fica gravado no perfil: depois de ligada, não dá para desligar.", L"Unlocks every map. It is stored in the profile: once on, it cannot be turned off.") },
                { TR(L"Invencível (novo, não existe no jogo original)", L"Invincible (new, not in the original game)"),
                  TR(L"A vida volta ao máximo a cada quadro, como o código ImJackCarver o tempo todo.", L"Health goes back to full every frame, like the code ImJackCarver all the time.") } };
            // de qual perfil: as trapacas valem para todos, mas fases e mapas ficam gravados no perfil com que se joga
            {
                const std::string& p = OpcoesAtuais().perfil;
                const std::wstring nome = p.empty() ? std::wstring(L"User 1") : std::wstring(p.begin(), p.end());
                const std::wstring texto = std::wstring(TR(L"Perfil:", L"Profile:")) + L" " + nome + L"\n" +
                    TR(L"As trapaças valem para todos os perfis. Fases e mapas ficam gravados neste perfil.",
                       L"Cheats apply to every profile. Levels and maps are stored in this profile.");
                CriarT(j, L"STATIC", texto.c_str(), SS_LEFT | SS_NOPREFIX, 16, 42, LARG - 32, 40, ID_PERFIL_T);
            }
            for (int i = 0; i < 6; i++)
            {
                g_marca[i] = *Opcao(i);
                CriarT(j, L"BUTTON", t[i].nome, WS_TABSTOP, 16, Y0T + i * PASSO_T, LARG - 32, 24, ID_CAIXA + i);
                CriarT(j, L"STATIC", t[i].desc, SS_LEFT, 48, Y0T + i * PASSO_T + 26, LARG - 64, 38, ID_DESC + i);
            }
            const int y = Y0T + 6 * PASSO_T;
            CriarT(j, L"STATIC", TR(L"As trapaças valem só no modo história (o jogo não deixa no multijogador). Munição, adrenalina, poderes"
                                    L" ferais e invencível não ficam gravados no save: desligando aqui, desligam de verdade.",
                                    L"Cheats work only in the story mode (the game does not allow them in multiplayer). Ammo, adrenaline,"
                                    L" feral abilities and invincible are not stored in the save: turning them off here really turns them off."),
                   SS_LEFT, 16, y + 4, LARG - 32, 52, ID_AVISO);
            CriarT(j, L"BUTTON", TR(L"FECHAR", L"CLOSE"), WS_TABSTOP, LARG - 16 - 140, y + 64, 140, 36, ID_FECHAR_T);
        }

        LRESULT CALLBACK Proc(HWND j, UINT msg, WPARAM wp, LPARAM lp)
        {
            switch (msg)
            {
            case WM_CREATE: Montar(j); return 0;
            case WM_COMMAND:
            {
                const int id = LOWORD(wp);
                if (id >= ID_CAIXA && id < ID_CAIXA + 6 && (HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED))
                {
                    const int i = id - ID_CAIXA;
                    // fases e mapas ficam gravados no perfil: ligar pede confirmacao e depois nao desliga mais
                    if (i == 3 || i == 4)
                    {
                        wchar_t nome[128] = {}; GetWindowTextW((HWND)lp, nome, 128);
                        if (g_marca[i]) { MessageBoxW(j, TR(L"Esta trapaça já fica gravada no perfil e não dá para desligar.", L"This cheat is stored in the profile and cannot be turned off."), nome, MB_ICONINFORMATION); return 0; }
                        if (MessageBoxW(j, TR(L"Esta trapaça fica gravada no perfil quando o jogo salvar e não dá para desligar depois. Ligar mesmo assim?",
                                           L"This cheat is stored in the profile when the game saves and cannot be turned off later. Turn it on anyway?"), nome,
                                        MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) return 0;
                    }
                    g_marca[i] = !g_marca[i];
                    *Opcao(i) = g_marca[i];
                    InvalidateRect((HWND)lp, nullptr, FALSE);
                    Log("[video] janela de trapacas: trapaca %d = %d", i, g_marca[i] ? 1 : 0);
                    Gravar();
                    return 0;
                }
                if (id == ID_FECHAR_T || id == IDCANCEL || id == IDOK) { DestroyWindow(j); return 0; }
                break;
            }
            case WM_CTLCOLORSTATIC:
            {
                const int id = GetDlgCtrlID((HWND)lp);
                // destaque: o aviso e as que ficam gravadas no perfil (fases, mapas)
                if (id == ID_AVISO || id == ID_DESC + 3 || id == ID_DESC + 4) return tema::CorTexto((HDC)wp, tema::AMBAR);
                return tema::CorTexto((HDC)wp, id >= ID_DESC && id < ID_DESC + 6 ? tema::TEXTO_FRACO : tema::TEXTO);
            }
            case WM_DRAWITEM:
            {
                auto* d = (const DRAWITEMSTRUCT*)lp;
                if (d->CtlID >= ID_CAIXA && d->CtlID < ID_CAIXA + 6) tema::DesenharCaixa(d, g_marca[d->CtlID - ID_CAIXA], g_fonte);
                else tema::DesenharBotao(d, false, tema::FonteBotao());
                return TRUE;
            }
            case WM_LBUTTONDOWN: SetFocus(j); return 0;
            case WM_CTLCOLORBTN: return (LRESULT)tema::PincelFundo();   // fundo dos botoes desenhados aqui (era branco ao voltar de fora da tela)
            case WM_ERASEBKGND: return 1;
            case WM_PAINT:
            {
                PAINTSTRUCT ps;
                HDC dc = BeginPaint(j, &ps);
                RECT r; GetClientRect(j, &r);
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
                HGDIOBJ antes = SelectObject(mem, bmp);
                FillRect(mem, &r, tema::PincelFundo());
                tema::Secao(mem, S(16), S(12), r.right - S(16), TR(L"TRAPAÇAS", L"CHEATS"));
                BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, antes);
                DeleteObject(bmp); DeleteDC(mem);
                EndPaint(j, &ps);
                return 0;
            }
            case WM_CLOSE: DestroyWindow(j); return 0;
            case WM_DESTROY:
                g_janelaT = nullptr;
                PostQuitMessage(0);
                return 0;
            }
            return DefWindowProcW(j, msg, wp, lp);
        }

        void Rodar()
        {
            static bool registrada = false;
            if (!registrada)
            {
                WNDCLASSW wc{};
                wc.lpfnWndProc = Proc;
                wc.hInstance = GetModuleHandleW(nullptr);
                wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
                wc.hbrBackground = tema::PincelFundo();
                wc.lpszClassName = L"PredatorTrapacas";
                RegisterClassW(&wc);
                registrada = true;
            }
            RECT area{ 0, 0, S(LARG), S(Y0T + 6 * PASSO_T + 64 + 36 + 16) };
            const DWORD estilo = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
            AdjustWindowRect(&area, estilo, FALSE);
            HWND j = CreateWindowExW(WS_EX_TOPMOST, L"PredatorTrapacas", TR(L"Trapaças - Far Cry Instincts Predator", L"Cheats - Far Cry Instincts Predator"),
                                     estilo, CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left, area.bottom - area.top,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!j) { Log("[video] a janela de trapacas nao abriu (erro %lu)", GetLastError()); return; }
            Log("[video] janela de trapacas aberta");
            g_janelaT = j;
            AplicarIcone(j);
            tema::TituloEscuro(j);
            RECT r; GetWindowRect(j, &r);
            const int w = r.right - r.left, h = r.bottom - r.top;
            SetWindowPos(j, nullptr, (GetSystemMetrics(SM_CXSCREEN) - w) / 2 + S(40), std::max(0, (GetSystemMetrics(SM_CYSCREEN) - h) / 2 + S(40)), 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER);
            ShowWindow(j, SW_SHOW);
            SetForegroundWindow(j);
            MSG m;
            while (GetMessageW(&m, nullptr, 0, 0) > 0)
            {
                if (IsDialogMessageW(j, &m)) continue;
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
    }
}

void TrapacasAbrirJanela()
{
    std::lock_guard lock(g_abrir);
    if (HWND j = trap::g_janelaT) { ShowWindow(j, SW_RESTORE); SetForegroundWindow(j); return; }
    std::thread(trap::Rodar).detach();
}

// ------------------------------------------------------------------ janela do save state (botao SAVE STATE da janela F2)
// As mesmas opcoes da aba SAVE STATE do launcher (teclas ligadas, tecla de salvar, tecla de carregar): cada mudanca vale
// na hora e vai para o opcoes.ini; SALVAR AGORA / CARREGAR AGORA pedem o mesmo que as teclas (save_state.cpp).
namespace
{
    namespace sst
    {
        enum : int { ID_LIGADO = 300, ID_SALVAR_T = 301, ID_CARREGAR_T = 302, ID_SALVAR_JA = 303, ID_CARREGAR_JA = 304, ID_DICA_S = 305, ID_FECHAR_S = 306,
                     ID_LISTA = 307, ID_APAGAR = 308, ID_TITULO_LISTA = 309, ID_RELOGIO = 310 };
        constexpr int LARG = 640, Y_LISTA = 282, ALT_LISTA = 170, Y_BOTOES = Y_LISTA + ALT_LISTA + 12;
        constexpr unsigned SEM_ESTADO = ~0u;   // item "nenhum estado" da lista vazia
        std::atomic<HWND> g_janelaS{ nullptr };
        bool g_ligado = true;
        unsigned g_versaoVista = ~0u;

        // enche a lista com os estados guardados (save_state.cpp), mantendo o escolhido
        void EncherLista(HWND j)
        {
            HWND lb = GetDlgItem(j, ID_LISTA);
            const int sel = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
            const unsigned idSel = sel >= 0 ? (unsigned)SendMessageW(lb, LB_GETITEMDATA, sel, 0) : SEM_ESTADO;
            g_versaoVista = SaveStateVersao();
            const auto lista = SaveStateLista();
            SendMessageW(lb, LB_RESETCONTENT, 0, 0);
            int novoSel = lista.empty() ? -1 : 0;
            for (size_t i = 0; i < lista.size(); i++)
            {
                const int k = (int)SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)lista[i].second.c_str());
                SendMessageW(lb, LB_SETITEMDATA, k, (LPARAM)lista[i].first);
                if (lista[i].first == idSel) novoSel = k;
            }
            if (lista.empty())
            {
                const int k = (int)SendMessageW(lb, LB_ADDSTRING, 0, (LPARAM)TR(L"(nenhum estado salvo nesta fase ainda: salve com a tecla ou SALVAR AGORA)",
                                                                                L"(no state saved in this level yet: save with the key or SAVE NOW)"));
                SendMessageW(lb, LB_SETITEMDATA, k, (LPARAM)SEM_ESTADO);
            }
            SendMessageW(lb, LB_SETCURSEL, novoSel, 0);
            EnableWindow(GetDlgItem(j, ID_CARREGAR_JA), !lista.empty());
            EnableWindow(GetDlgItem(j, ID_APAGAR), !lista.empty());
        }

        unsigned Escolhido(HWND j)
        {
            HWND lb = GetDlgItem(j, ID_LISTA);
            const int sel = (int)SendMessageW(lb, LB_GETCURSEL, 0, 0);
            return sel >= 0 ? (unsigned)SendMessageW(lb, LB_GETITEMDATA, sel, 0) : SEM_ESTADO;
        }

        HWND CriarS(HWND pai, const wchar_t* classe, const wchar_t* texto, DWORD estilo, int x, int y, int w, int h, int id)
        {
            if (!wcscmp(classe, L"BUTTON")) estilo |= BS_OWNERDRAW;
            HWND c = CreateWindowExW(0, classe, texto, WS_CHILD | WS_VISIBLE | estilo, S(x), S(y), S(w), S(h), pai,
                                     (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)g_fonte, TRUE);
            if (!wcscmp(classe, WC_COMBOBOXW)) tema::ListaEscura(c);
            if (id == ID_FECHAR_S || id == ID_SALVAR_JA || id == ID_CARREGAR_JA || id == ID_APAGAR) tema::AcompanharMouse(c);
            return c;
        }

        void ListaTecla(HWND j, int id, int y, const wchar_t* rotulo, int vk)
        {
            CriarS(j, L"STATIC", rotulo, 0, 16, y + 4, 200, 20, -1);
            HWND cb = CriarS(j, WC_COMBOBOXW, L"", CBS_DROPDOWNLIST | WS_TABSTOP | WS_VSCROLL, 220, y, 160, 240, id);
            for (int i = 0; i < SAVESTATE_N_TECLAS; i++) SendMessageW(cb, CB_ADDSTRING, 0, (LPARAM)SaveStateNomeTecla(i));
            SendMessageW(cb, CB_SETCURSEL, std::max(0, SaveStateIndice(vk)), 0);
        }

        void Montar(HWND j)
        {
            const Opcoes& o = OpcoesAtuais();
            g_ligado = o.saveState;
            CriarS(j, L"BUTTON", TR(L"Teclas de salvar e carregar o estado ligadas", L"Save and load state keys on"), WS_TABSTOP, 16, 44, LARG - 32, 24, ID_LIGADO);
            ListaTecla(j, ID_SALVAR_T, 80, TR(L"Salvar o estado:", L"Save state:"), o.saveStateSalvar);
            ListaTecla(j, ID_CARREGAR_T, 116, TR(L"Carregar o estado:", L"Load state:"), o.saveStateCarregar);
            CriarS(j, L"STATIC", TR(L"Salva o ponto exato em que você está na fase (posição, vida, munição, inimigos) e volta a ele quando quiser."
                                    L" A tecla de carregar volta ao mais novo; na lista dá para escolher outro (até 10 por fase). Os estados ficam"
                                    L" guardados no perfil, por fase, e continuam depois de voltar ao menu ou fechar o jogo (o seu jogo salvo não"
                                    L" muda). Não funciona no multijogador, nem para salvar durante uma cena.",
                                    L"Saves the exact point where you are in the level (position, health, ammo, enemies) and goes back to it whenever"
                                    L" you want. The load key goes back to the newest; in the list you can pick another (up to 10 per level). States"
                                    L" are kept in the profile, per level, and stay after going back to the menu or closing the game (your saved"
                                    L" game does not change). It does not work in multiplayer, nor for saving during a cutscene."),
                   SS_LEFT, 16, 156, LARG - 32, 96, ID_DICA_S);
            CriarS(j, L"STATIC", TR(L"Estados salvos (o mais novo em cima; clique duplo carrega):", L"Saved states (newest on top; double-click loads):"),
                   0, 16, Y_LISTA - 24, LARG - 32, 20, ID_TITULO_LISTA);
            CriarS(j, L"LISTBOX", L"", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_BORDER | WS_TABSTOP, 16, Y_LISTA, LARG - 32, ALT_LISTA, ID_LISTA);
            CriarS(j, L"BUTTON", TR(L"SALVAR AGORA", L"SAVE NOW"), WS_TABSTOP, 16, Y_BOTOES, 140, 36, ID_SALVAR_JA);
            CriarS(j, L"BUTTON", TR(L"CARREGAR ESCOLHIDO", L"LOAD SELECTED"), WS_TABSTOP, 166, Y_BOTOES, 200, 36, ID_CARREGAR_JA);
            CriarS(j, L"BUTTON", TR(L"APAGAR", L"DELETE"), WS_TABSTOP, 376, Y_BOTOES, 110, 36, ID_APAGAR);
            CriarS(j, L"BUTTON", TR(L"FECHAR", L"CLOSE"), WS_TABSTOP, LARG - 16 - 120, Y_BOTOES, 120, 36, ID_FECHAR_S);
            EncherLista(j);
            SetTimer(j, ID_RELOGIO, 300, nullptr);   // a lista muda pelo jogo (tecla de salvar)
        }

        // tecla escolhida numa lista; se for a mesma da outra, a outra fica com a que esta tinha (nunca as duas iguais)
        void MudouTecla(HWND j, int id)
        {
            Opcoes& o = OpcoesAtuais();
            const int vk = SAVESTATE_TECLAS[std::clamp((int)SendDlgItemMessageW(j, id, CB_GETCURSEL, 0, 0), 0, SAVESTATE_N_TECLAS - 1)];
            int& esta = id == ID_SALVAR_T ? o.saveStateSalvar : o.saveStateCarregar;
            int& outra = id == ID_SALVAR_T ? o.saveStateCarregar : o.saveStateSalvar;
            if (vk == outra)
            {
                outra = esta;
                SendDlgItemMessageW(j, id == ID_SALVAR_T ? ID_CARREGAR_T : ID_SALVAR_T, CB_SETCURSEL, std::max(0, SaveStateIndice(outra)), 0);
            }
            esta = vk;
            Log("[video] janela do save state: salvar = %d, carregar = %d", o.saveStateSalvar, o.saveStateCarregar);
            Gravar();
        }

        LRESULT CALLBACK Proc(HWND j, UINT msg, WPARAM wp, LPARAM lp)
        {
            switch (msg)
            {
            case WM_CREATE: Montar(j); return 0;
            case WM_COMMAND:
            {
                const int id = LOWORD(wp);
                const bool clique = HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED;
                if (id == ID_LIGADO && clique)
                {
                    g_ligado = !g_ligado;
                    OpcoesAtuais().saveState = g_ligado;
                    InvalidateRect((HWND)lp, nullptr, FALSE);
                    Log("[video] janela do save state: teclas = %d", g_ligado ? 1 : 0);
                    Gravar();
                    return 0;
                }
                if ((id == ID_SALVAR_T || id == ID_CARREGAR_T) && HIWORD(wp) == CBN_SELCHANGE) { MudouTecla(j, id); return 0; }
                const bool duplo = id == ID_LISTA && HIWORD(wp) == LBN_DBLCLK;
                if (((id == ID_SALVAR_JA || id == ID_CARREGAR_JA) && clique) || duplo)
                {
                    // feito no proximo quadro do jogo numa fase
                    if (id == ID_SALVAR_JA) SaveStatePedir(false);
                    else if (const unsigned e = Escolhido(j); e != SEM_ESTADO) SaveStateCarregarId(e);
                    else return 0;
                    if (HWND jogo = GetGameWindow()) SetForegroundWindow(jogo);   // volta para o jogo, que mostra o aviso
                    return 0;
                }
                if (id == ID_APAGAR && clique)
                {
                    if (const unsigned e = Escolhido(j); e != SEM_ESTADO) { SaveStateApagarId(e); EncherLista(j); }
                    return 0;
                }
                if (id == ID_FECHAR_S || id == IDCANCEL || id == IDOK) { DestroyWindow(j); return 0; }
                break;
            }
            case WM_TIMER:
                if (wp == ID_RELOGIO && SaveStateVersao() != g_versaoVista) EncherLista(j);
                return 0;
            case WM_CTLCOLORSTATIC:
                return tema::CorTexto((HDC)wp, GetDlgCtrlID((HWND)lp) == ID_DICA_S ? tema::TEXTO_FRACO : tema::TEXTO);
            case WM_CTLCOLOREDIT:
            case WM_CTLCOLORLISTBOX:
                return tema::CorCampo((HDC)wp);
            case WM_DRAWITEM:
            {
                auto* d = (const DRAWITEMSTRUCT*)lp;
                if (d->CtlID == ID_LIGADO) tema::DesenharCaixa(d, g_ligado, g_fonte);                else tema::DesenharBotao(d, false, tema::FonteBotao());
                return TRUE;
            }
            case WM_LBUTTONDOWN: SetFocus(j); return 0;
            case WM_CTLCOLORBTN: return (LRESULT)tema::PincelFundo();
            case WM_ERASEBKGND: return 1;
            case WM_PAINT:
            {
                PAINTSTRUCT ps;
                HDC dc = BeginPaint(j, &ps);
                RECT r; GetClientRect(j, &r);
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
                HGDIOBJ antes = SelectObject(mem, bmp);
                FillRect(mem, &r, tema::PincelFundo());
                tema::Secao(mem, S(16), S(12), r.right - S(16), L"SAVE STATE");
                BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, antes);
                DeleteObject(bmp); DeleteDC(mem);
                EndPaint(j, &ps);
                return 0;
            }
            case WM_CLOSE: DestroyWindow(j); return 0;
            case WM_DESTROY:
                g_janelaS = nullptr;
                PostQuitMessage(0);
                return 0;
            }
            return DefWindowProcW(j, msg, wp, lp);
        }

        void Rodar()
        {
            static bool registrada = false;
            if (!registrada)
            {
                WNDCLASSW wc{};
                wc.lpfnWndProc = Proc;
                wc.hInstance = GetModuleHandleW(nullptr);
                wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
                wc.hbrBackground = tema::PincelFundo();
                wc.lpszClassName = L"PredatorSaveState";
                RegisterClassW(&wc);
                registrada = true;
            }
            RECT area{ 0, 0, S(LARG), S(Y_BOTOES + 36 + 16) };
            const DWORD estilo = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
            AdjustWindowRect(&area, estilo, FALSE);
            HWND j = CreateWindowExW(WS_EX_TOPMOST, L"PredatorSaveState", L"Save state - Far Cry Instincts Predator",
                                     estilo, CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left, area.bottom - area.top,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!j) { Log("[video] a janela do save state nao abriu (erro %lu)", GetLastError()); return; }
            Log("[video] janela do save state aberta");
            g_janelaS = j;
            AplicarIcone(j);
            tema::TituloEscuro(j);
            RECT r; GetWindowRect(j, &r);
            const int w = r.right - r.left, h = r.bottom - r.top;
            SetWindowPos(j, nullptr, (GetSystemMetrics(SM_CXSCREEN) - w) / 2 + S(40), std::max(0, (GetSystemMetrics(SM_CYSCREEN) - h) / 2 + S(40)), 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER);
            ShowWindow(j, SW_SHOW);
            SetForegroundWindow(j);
            MSG m;
            while (GetMessageW(&m, nullptr, 0, 0) > 0)
            {
                if (IsDialogMessageW(j, &m)) continue;
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
    }
}

void SaveStateAbrirJanela()
{
    std::lock_guard lock(g_abrir);
    if (HWND j = sst::g_janelaS) { ShowWindow(j, SW_RESTORE); SetForegroundWindow(j); return; }
    std::thread(sst::Rodar).detach();
}

// ------------------------------------------------------------------ janela de desempenho (botao DESEMPENHO da janela F2)
// As mudancas de desempenho da 1.0.1 uma a uma (desempenho.h; as mesmas caixas da aba OUTROS do launcher), para quem
// joga comparar no proprio PC: as seis primeiras valem na hora (lidas a cada uso), as duas ultimas ao abrir o jogo.
// Cada troca vai para o opcoes.ini e para o log ("[desempenho]"); render.cpp anota a cada 10 s o FPS e a variacao.
namespace
{
    namespace desj
    {
        enum : int { ID_CAIXA = 400, ID_DESC = 420, ID_AVISO = 440, ID_FECHAR_D = 441, ID_TODAS = 442 };
        constexpr int LARG = 840, Y0D = 100, PASSO_D = 66;
        std::atomic<HWND> g_janelaD{ nullptr };
        bool g_marca[desemp::N] = {};

        HWND CriarD(HWND pai, const wchar_t* classe, const wchar_t* texto, DWORD estilo, int x, int y, int w, int h, int id)
        {
            if (!wcscmp(classe, L"BUTTON")) estilo |= BS_OWNERDRAW;
            HWND c = CreateWindowExW(0, classe, texto, WS_CHILD | WS_VISIBLE | estilo, S(x), S(y), S(w), S(h), pai,
                                     (HMENU)(INT_PTR)id, GetModuleHandleW(nullptr), nullptr);
            SendMessageW(c, WM_SETFONT, (WPARAM)g_fonte, TRUE);
            if (id == ID_FECHAR_D || id == ID_TODAS) tema::AcompanharMouse(c);
            return c;
        }

        void Montar(HWND j)
        {
            CriarD(j, L"STATIC", desemp::Aviso(), SS_LEFT, 16, 42, LARG - 32, 52, ID_AVISO);
            for (int i = 0; i < desemp::N; i++)
            {
                g_marca[i] = *desemp::Opcao(OpcoesAtuais(), i);
                CriarD(j, L"BUTTON", desemp::Nome(i), WS_TABSTOP, 16, Y0D + i * PASSO_D, LARG - 32, 24, ID_CAIXA + i);
                CriarD(j, L"STATIC", desemp::Descricao(i), SS_LEFT, 48, Y0D + i * PASSO_D + 25, LARG - 64, 40, ID_DESC + i);
            }
            const int y = Y0D + desemp::N * PASSO_D + 8;
            CriarD(j, L"BUTTON", TR(L"LIGAR TODAS (1.0.1)", L"TURN ALL ON (1.0.1)"), WS_TABSTOP, 16, y, 240, 36, ID_TODAS);
            CriarD(j, L"BUTTON", TR(L"FECHAR", L"CLOSE"), WS_TABSTOP, LARG - 16 - 140, y, 140, 36, ID_FECHAR_D);
        }

        void Trocar(HWND j, int i, bool v)
        {
            g_marca[i] = v;
            *desemp::Opcao(OpcoesAtuais(), i) = v;
            InvalidateRect(GetDlgItem(j, ID_CAIXA + i), nullptr, FALSE);
            Log("[desempenho] janela F2: %s = %d%s", desemp::Chave(i), v ? 1 : 0, i >= desemp::N_NA_HORA ? " (vale na proxima vez que o jogo abrir)" : "");
        }

        LRESULT CALLBACK Proc(HWND j, UINT msg, WPARAM wp, LPARAM lp)
        {
            switch (msg)
            {
            case WM_CREATE: Montar(j); return 0;
            case WM_COMMAND:
            {
                const int id = LOWORD(wp);
                const bool clique = HIWORD(wp) == BN_CLICKED || HIWORD(wp) == BN_DOUBLECLICKED;
                if (id >= ID_CAIXA && id < ID_CAIXA + desemp::N && clique) { Trocar(j, id - ID_CAIXA, !g_marca[id - ID_CAIXA]); Gravar(); return 0; }
                if (id == ID_TODAS && clique)
                {
                    for (int i = 0; i < desemp::N; i++) if (!g_marca[i]) Trocar(j, i, true);
                    Gravar();
                    return 0;
                }
                if (id == ID_FECHAR_D || id == IDCANCEL || id == IDOK) { DestroyWindow(j); return 0; }
                break;
            }
            case WM_CTLCOLORSTATIC:
            {
                const int id = GetDlgCtrlID((HWND)lp);
                if (id == ID_AVISO) return tema::CorTexto((HDC)wp, tema::AMBAR);
                return tema::CorTexto((HDC)wp, id >= ID_DESC && id < ID_DESC + desemp::N ? tema::TEXTO_FRACO : tema::TEXTO);
            }
            case WM_DRAWITEM:
            {
                auto* d = (const DRAWITEMSTRUCT*)lp;
                if (d->CtlID >= ID_CAIXA && d->CtlID < ID_CAIXA + desemp::N) tema::DesenharCaixa(d, g_marca[d->CtlID - ID_CAIXA], g_fonte);
                else tema::DesenharBotao(d, false, tema::FonteBotao());
                return TRUE;
            }
            case WM_LBUTTONDOWN: SetFocus(j); return 0;
            case WM_CTLCOLORBTN: return (LRESULT)tema::PincelFundo();
            case WM_ERASEBKGND: return 1;
            case WM_PAINT:
            {
                PAINTSTRUCT ps;
                HDC dc = BeginPaint(j, &ps);
                RECT r; GetClientRect(j, &r);
                HDC mem = CreateCompatibleDC(dc);
                HBITMAP bmp = CreateCompatibleBitmap(dc, r.right, r.bottom);
                HGDIOBJ antes = SelectObject(mem, bmp);
                FillRect(mem, &r, tema::PincelFundo());
                tema::Secao(mem, S(16), S(12), r.right - S(16), TR(L"DESEMPENHO (TESTE)", L"PERFORMANCE (TEST)"));
                BitBlt(dc, 0, 0, r.right, r.bottom, mem, 0, 0, SRCCOPY);
                SelectObject(mem, antes);
                DeleteObject(bmp); DeleteDC(mem);
                EndPaint(j, &ps);
                return 0;
            }
            case WM_CLOSE: DestroyWindow(j); return 0;
            case WM_DESTROY:
                g_janelaD = nullptr;
                PostQuitMessage(0);
                return 0;
            }
            return DefWindowProcW(j, msg, wp, lp);
        }

        void Rodar()
        {
            static bool registrada = false;
            if (!registrada)
            {
                WNDCLASSW wc{};
                wc.lpfnWndProc = Proc;
                wc.hInstance = GetModuleHandleW(nullptr);
                wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
                wc.hbrBackground = tema::PincelFundo();
                wc.lpszClassName = L"PredatorDesempenho";
                RegisterClassW(&wc);
                registrada = true;
            }
            RECT area{ 0, 0, S(LARG), S(Y0D + desemp::N * PASSO_D + 8 + 36 + 16) };
            const DWORD estilo = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN;
            AdjustWindowRect(&area, estilo, FALSE);
            HWND j = CreateWindowExW(WS_EX_TOPMOST, L"PredatorDesempenho", TR(L"Desempenho - Far Cry Instincts Predator", L"Performance - Far Cry Instincts Predator"),
                                     estilo, CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left, area.bottom - area.top,
                                     nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!j) { Log("[video] a janela de desempenho nao abriu (erro %lu)", GetLastError()); return; }
            Log("[video] janela de desempenho aberta");
            g_janelaD = j;
            AplicarIcone(j);
            tema::TituloEscuro(j);
            RECT r; GetWindowRect(j, &r);
            const int w = r.right - r.left, h = r.bottom - r.top;
            SetWindowPos(j, nullptr, (GetSystemMetrics(SM_CXSCREEN) - w) / 2 + S(40), std::max(0, (GetSystemMetrics(SM_CYSCREEN) - h) / 2 + S(40)), 0, 0,
                         SWP_NOSIZE | SWP_NOZORDER);
            ShowWindow(j, SW_SHOW);
            SetForegroundWindow(j);
            MSG m;
            while (GetMessageW(&m, nullptr, 0, 0) > 0)
            {
                if (IsDialogMessageW(j, &m)) continue;
                TranslateMessage(&m);
                DispatchMessageW(&m);
            }
        }
    }
}

void DesempenhoAbrirJanela()
{
    std::lock_guard lock(g_abrir);
    if (HWND j = desj::g_janelaD) { ShowWindow(j, SW_RESTORE); SetForegroundWindow(j); return; }
    std::thread(desj::Rodar).detach();
}
