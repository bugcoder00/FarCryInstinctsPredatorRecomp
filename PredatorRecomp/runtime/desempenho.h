// Opcoes de desempenho (teste das mudancas da 1.0.1, issues #21 e #22 do GitHub): cada uma liga/desliga uma mudanca de
// desempenho da 1.0.1, para quem joga comparar no proprio PC. Ficam no opcoes.ini (perf_*), na janela F2 > DESEMPENHO
// (as seis primeiras valem na hora: sao lidas a cada uso) e na aba OUTROS do launcher. A variavel FCRECOMP_* de cada
// uma (DIAGNOSTICO.md), se existir, vale mais que a opcao.
#pragma once
#include "opcoes.h"
#include <cstdlib>

namespace desemp
{
    // variavel "=0 desliga": -1 = nao existe, 0/1
    inline int EnvLiga(const char* nome) { const char* e = getenv(nome); return e ? (atoi(e) != 0 ? 1 : 0) : -1; }
    // variavel que desliga so por existir: -1 = nao existe, 0 = desligada
    inline int EnvDesliga(const char* nome) { return getenv(nome) ? 0 : -1; }
    inline bool Valor(int env, bool opcao) { return env >= 0 ? env != 0 : opcao; }

    // placa em que o DirectX 12 abriu (render.cpp; -1 = ainda nao se sabe). 1.0.2, issue #22 (teste em 3 PCs): o vertex
    // shader generico corrige a imagem corrompida das Intel, mas numa AMD deixava o jogo menos fluido; o envio parcial
    // tirava 10 a 20% de FPS das Intel integradas e nao mudava nada na AMD dedicada (numa AMD integrada, desligado, o
    // FPS caia 20%: 37,5 -> 30,3 na 26_shantynight). Os dois so dependem de ser Intel.
    inline int g_placaIntel = -1, g_placaIntegrada = -1;

    inline bool DesenhoEspera() { static const int e = EnvLiga("FCRECOMP_DESENHONOVO"); return Valor(e, OpcoesAtuais().perfDesenhoEspera); }
    inline bool CameraSemAtraso() { static const int e = EnvLiga("FCRECOMP_CAMTARDIA"); return Valor(e, OpcoesAtuais().perfCameraSemAtraso); }
    inline bool GramaProf() { static const int e = EnvLiga("FCRECOMP_GRAMAPROF"); return Valor(e, OpcoesAtuais().perfGramaProf); }
    inline bool OclusaoEspera() { static const int e = EnvDesliga("FCRECOMP_OCLUSAOSEMESPERA"); return Valor(e, OpcoesAtuais().perfOclusaoEspera); }
    // desenhos entre os envios parciais (0 = so na troca de imagem)
    inline unsigned EnvioParcial()
    {
        static const int e = getenv("FCRECOMP_ENVIOPARCIAL") ? atoi(getenv("FCRECOMP_ENVIOPARCIAL")) : -1;
        return e >= 0 ? (unsigned)e : OpcoesAtuais().perfEnvioParcial && g_placaIntel != 1 ? 400u : 0u;
    }
    inline bool Atalhos() { return OpcoesAtuais().perfAtalhos; }   // cada atalho tambem tem a sua variavel (veja onde e usado)
    // estas duas so ao abrir o jogo (trocar no meio refaria todos os shaders e pipelines)
    // so em placa Intel; fica fixo depois que a placa e conhecida (o log do comeco chama antes)
    inline bool VsGenerico()
    {
        static int fixo = -1;
        if (fixo >= 0) return fixo != 0;
        // FCRECOMP_SEMVSATRIB desliga; FCRECOMP_VSGENERICO=1 liga em qualquer placa (testes)
        const bool forcar = getenv("FCRECOMP_VSGENERICO") && atoi(getenv("FCRECOMP_VSGENERICO")) != 0;
        const bool v = Valor(EnvDesliga("FCRECOMP_SEMVSATRIB"), forcar || (OpcoesAtuais().perfVsGenerico && g_placaIntel != 0));
        if (g_placaIntel >= 0) fixo = v ? 1 : 0;
        return v;
    }
    inline bool PrepararFundo() { static const bool v = !getenv("FCRECOMP_PREPARARANTES") && OpcoesAtuais().perfPrepararFundo; return v; }
    // o que esta valendo de verdade (opcao ou variavel), na ordem da janela: "11111111" (log)
    inline void EmUso(char* s)
    {
        const bool v[] = { DesenhoEspera(), CameraSemAtraso(), GramaProf(), OclusaoEspera(), EnvioParcial() != 0, Atalhos(), VsGenerico(), PrepararFundo() };
        for (int i = 0; i < 8; i++) s[i] = v[i] ? '1' : '0';
        s[8] = 0;
    }
}

// textos das opcoes (launcher e janela F2), na ordem de Opcao(i)
#include "idioma.h"
namespace desemp
{
    constexpr int N = 8;
    constexpr int N_NA_HORA = 6;   // as primeiras valem na hora; as duas ultimas ao abrir o jogo
    inline bool* Opcao(Opcoes& o, int i)
    {
        bool* v[N] = { &o.perfDesenhoEspera, &o.perfCameraSemAtraso, &o.perfGramaProf, &o.perfOclusaoEspera, &o.perfEnvioParcial,
                       &o.perfAtalhos, &o.perfVsGenerico, &o.perfPrepararFundo };
        return v[i < 0 ? 0 : i >= N ? N - 1 : i];
    }
    inline const char* Chave(int i)   // opcoes.ini
    {
        static const char* c[N] = { "perf_desenho_espera", "perf_camera_sem_atraso", "perf_grama_prof", "perf_oclusao_espera",
                                    "perf_envio_parcial", "perf_atalhos", "perf_vs_generico", "perf_preparar_fundo" };
        return c[i < 0 ? 0 : i >= N ? N - 1 : i];
    }
    inline const wchar_t* Nome(int i)
    {
        switch (i)
        {
        case 0: return TR(L"Desenho do passo atual a 30 FPS (mouse mais rápido)", L"Draw the current step at 30 FPS (faster mouse)");
        case 1: return TR(L"Câmera sem o atraso de um quadro", L"Camera without the one-frame delay");
        case 2: return TR(L"Segunda passada da grama perto da cachoeira", L"Second grass pass near the waterfall");
        case 3: return TR(L"Esperar a contagem da oclusão (até 4 ms por quadro)", L"Wait for the occlusion count (up to 4 ms per frame)");
        case 4: return TR(L"Envio parcial dos comandos (fora de placa Intel)", L"Partial command submission (not on Intel cards)");
        case 5: return TR(L"Atalhos na tradução dos desenhos", L"Shortcuts in draw translation");
        case 6: return TR(L"Vertex shader genérico em placa Intel (vale ao abrir o jogo)", L"Generic vertex shader on Intel cards (applies when the game starts)");
        default: return TR(L"Preparar os shaders em segundo plano (vale ao abrir o jogo)", L"Prepare shaders in the background (applies when the game starts)");
        }
    }
    inline const wchar_t* Descricao(int i)
    {
        switch (i)
        {
        case 0: return TR(L"A 30 FPS o desenho espera o passo do jogo (até 12 ms) para mostrar o giro do mouse mais cedo. A 45 e 60 FPS não espera.",
                          L"At 30 FPS the drawing waits for the game step (up to 12 ms) to show the mouse turn sooner. At 45 and 60 FPS it does not wait.");
        case 1: return TR(L"O giro do mouse ou do analógico aparece no mesmo quadro. Desligada, volta o atraso do jogo original.",
                          L"The mouse or stick turn shows in the same frame. Off, the original game's delay comes back.");
        case 2: return TR(L"Com a cachoeira da 02_Native à vista, a grama perto da câmera é desenhada de novo só na profundidade, para a cachoeira não aparecer por cima dela.",
                          L"With the 02_Native waterfall in view, the grass near the camera is drawn again into depth only, so the waterfall does not show over it.");
        case 3: return TR(L"O jogo espera a placa contar o que está visível, para brilhos e faróis não atravessarem paredes e pedras.",
                          L"The game waits for the graphics card to count what is visible, so glows and headlights do not show through walls and rocks.");
        case 4: return TR(L"Os comandos vão para a placa a cada 400 desenhos, para ela começar antes do fim do quadro. Em placa Intel fica sempre desligado.",
                          L"Commands go to the graphics card every 400 draws, so it starts before the frame ends. Always off on Intel cards.");
        case 5: return TR(L"Reusa tabelas de texturas e shaders já carregados e copia os registradores em bloco (menos trabalho do processador).",
                          L"Reuses texture tables and already loaded shaders and copies the registers in blocks (less CPU work).");
        case 6: return TR(L"Um vertex shader para todas as variantes; corrige a imagem corrompida das placas Intel. Em AMD e NVIDIA fica sempre desligado (um por variante, como na 1.0.0).",
                          L"One vertex shader for every variant; fixes the corrupted image on Intel cards. Always off on AMD and NVIDIA (one per variant, like in 1.0.0).");
        default: return TR(L"Os shaders do disco são compilados com o jogo já aberto. Desligado, tudo antes de abrir, como na 1.0.0.",
                           L"The shaders on disk are compiled with the game already open. Off, everything before it opens, like in 1.0.0.");
        }
    }
    inline const wchar_t* Aviso()
    {
        return TR(L"Mudanças de desempenho da 1.0.1, para comparar no seu PC: todas ligadas = padrão. Desligue uma de cada vez e compare o FPS no mesmo lugar"
                  L" (Mostrar FPS e ms). As seis primeiras valem na hora; as duas últimas, na próxima vez que o jogo abrir.",
                  L"The 1.0.1 performance changes, to compare on your PC: all on = default. Turn them off one at a time and compare the FPS in the same place"
                  L" (Show FPS and ms). The first six apply right away; the last two, the next time the game starts.");
    }
}
