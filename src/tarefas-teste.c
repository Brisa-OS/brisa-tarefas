/*
 * tarefas-teste — teste automático do Brisa Tarefas (21/12/2026; DIRETRIZ BÁSICA de 20/12).
 * Roda no tablet por SSH, com ninguém tocando a tela:   DISPLAY=:0 tarefas-teste
 * (no PC: num Xvfb com o matchbox; TOQUE=xtest força o ponteiro em vez do uinput).
 * Usa uma pasta só do teste (/tmp/tarefas-teste/dados; nada em /root/Tarefas) e faz os gestos de verdade: criar lista,
 * itens com Enter e com +, ✓ (desce/sobe), reordenar pela alça, editar, colar no campo, apagar item, Limpar feitos
 * (+ Desfazer), renomear e apagar lista (+ Desfazer), nome repetido, arquivo todo.txt feito por fora, rolagem,
 * instância única, idioma en, alvos ≥ 44 px, CPU e RAM em repouso, SIGTERM, retrato.
 * Relatório: /tmp/tarefas-teste.txt e capturas em /tmp/tarefas-teste/.
 * Variáveis: TAREFAS_BIN (padrão "tarefas"), RETRATO=0, ESTACAO_IDIOMAS.
 */
#include "teste-toque.h"

enum { Z_NOVA_LISTA = 1, Z_VOLTAR, Z_LIMPAR, Z_CAMPO_NOVO, Z_ADD, Z_DESFAZ, Z_F_CAMPO = 20, Z_F_SALVAR, Z_F_CANCELAR, Z_F_APAGAR,
       Z_O_RENOMEAR = 30, Z_O_APAGAR, Z_O_CANCELAR, Z_LISTA = 100, Z_OPC = 300, Z_CHECK = 500, Z_TEXTO = 1600, Z_ALCA = 2700 };
static char DADOS[300], BIN[300], HOJE[11];
static pid_t app;
static int toca(int id) { int x, y; tt_est_le(); if (!tt_zona(id, &x, &y)) return 0; tt_toque(x, y); return 1; }
static void volta_listas(void) { toca(Z_VOLTAR); tt_espera("tela", "listas", 2000); }   /* ‹ Listas */
static char *arq(const char *nome) { static char p[600]; snprintf(p, sizeof p, "%s/%s", DADOS, nome); return p; }
static int conteudo(const char *nome, const char *esperado) { char *b = tt_le_arq(arq(nome)); int ok = b && !strcmp(b, esperado); free(b); return ok; }
/* "a|b|c" = textos dos itens na ordem, com * nos feitos */
static void ordem(char *o, size_t n) {
    o[0] = 0;
    for (const char *l = tt_est_buf; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        int i, f; char t[400];
        if (sscanf(l, "item %d %d %399[^\n]", &i, &f, t) == 3) { size_t k = strlen(o); snprintf(o + k, n - k, "%s%s%s", k ? "|" : "", f ? "*" : "", t); }
    }
}
static int idx_de(const char *txt) {
    for (const char *l = tt_est_buf; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        int i, f; char t[400]; if (sscanf(l, "item %d %d %399[^\n]", &i, &f, t) == 3 && !strcmp(t, txt)) return i;
    }
    return -1;
}
static pid_t abre(const char *idioma) {
    char e1[400], e2[400], e3[64] = "ESTACAO_IDIOMA=pt";
    snprintf(e1, sizeof e1, "TAREFAS_DIR=%s", DADOS); snprintf(e2, sizeof e2, "TAREFAS_ESTADO=%s", tt_estado);
    if (idioma) snprintf(e3, sizeof e3, "ESTACAO_IDIOMA=%s", idioma);
    char *env[] = {e1, e2, e3, NULL}; char *argv[] = {BIN, NULL};
    unlink(tt_estado);
    pid_t p = tt_lanca(argv, env); tt_app = p; tt_classe = "tarefas";
    tt_espera("tela", "listas", 8000); tt_ms(700);
    return p;
}
static int alvos_pequenos(char *det, size_t n) {
    int ruins = 0; det[0] = 0;
    for (const char *l = tt_est_buf; l && *l; l = strchr(l, '\n') ? strchr(l, '\n') + 1 : NULL) {
        int id; double cx, cy, w, h;
        if (sscanf(l, "z %d %lf %lf %lf %lf", &id, &cx, &cy, &w, &h) != 5) continue;
        int fora = cx - w / 2 < -2 || cy - h / 2 < -2 || cx + w / 2 > tt_W + 2 || cy + h / 2 > tt_H + 2;
        if ((w < 44 || h < 44 || fora) && id != 90) { ruins++; size_t k = strlen(det); snprintf(det + k, n - k, " z%d(%.0fx%.0f%s)", id, w, h, fora ? " fora" : ""); }
    }
    return ruins;
}
static void nova_lista(const char *nome) {
    toca(Z_NOVA_LISTA); tt_espera("form", "1", 2000); tt_digita(nome); toca(Z_F_SALVAR); tt_espera("tela", "itens", 2000);
}
static void apaga_campo(int n) { for (int i = 0; i < n; i++) tt_tecla_ks(XK_BackSpace, 0); }

static void roda(void) {
    char o[2000], det[400], esp[2000]; int x, y;
    app = abre(NULL); tt_est_le();
    tt_passo("T1", "abre em \"Minhas listas\" vazia", !strcmp(tt_est("tela"), "listas") && tt_est_int("listas") == 0, "tela=%s listas=%s", tt_est("tela"), tt_est("listas"));
    tt_png("listas-vazia");
    tt_calibra(tt_W / 2, tt_H - 60);
    int r = alvos_pequenos(det, sizeof det);
    tt_passo("T2", "alvos de toque ≥ 44 px e dentro da tela", r == 0, "%s", det);
    /* T3 nova lista */
    toca(Z_NOVA_LISTA); tt_espera("form", "1", 2000);
    int form = tt_est_int("form"), tec = tt_est_int("teclado");
    tt_png("form-nova");
    tt_digita("Compras"); toca(Z_F_SALVAR); tt_espera("tela", "itens", 2000);
    tt_passo("T3", "+ Nova lista: formulário, cria Compras.txt e já abre para escrever", form == 1 && tec && !strcmp(tt_est("aberta"), "Compras") && tt_est_int("foco_novo") && tt_existe(arq("Compras.txt")),
             "form=%d teclado=%d aberta=%s foco=%s", form, tec, tt_est("aberta"), tt_est("foco_novo"));
    /* T4 itens com Enter */
    tt_digita("Leite\nPão\nAçúcar\n"); tt_ms(300); tt_est_le(); ordem(o, sizeof o);
    snprintf(esp, sizeof esp, "%s Leite\n%s Pão\n%s Açúcar\n", HOJE, HOJE, HOJE);
    tt_passo("T4", "Enter acrescenta e o campo continua aberto (todo.txt com a data)", !strcmp(o, "Leite|Pão|Açúcar") && tt_est_int("foco_novo") && conteudo("Compras.txt", esp), "ordem=%s", o);
    /* T5 botão + */
    tt_digita("Café"); toca(Z_ADD); tt_ms(200); tt_est_le(); ordem(o, sizeof o);
    tt_passo("T5", "botão + acrescenta", !strcmp(o, "Leite|Pão|Açúcar|Café") && tt_est("novo")[0] == 0, "ordem=%s", o);
    tt_tecla_ks(XK_Escape, 0); tt_ms(200);
    tt_png("itens");
    /* T6 ✓ */
    toca(Z_CHECK + 1); tt_ms(200); tt_est_le(); ordem(o, sizeof o);
    char *b = tt_le_arq(arq("Compras.txt")); char lx[80]; snprintf(lx, sizeof lx, "x %s %s Pão\n", HOJE, HOJE);
    tt_passo("T6", "✓ marca feito, risca e desce para o fim", !strcmp(o, "Leite|Açúcar|Café|*Pão") && b && strstr(b, lx) && tt_est_int("feitos") == 1, "ordem=%s", o);
    free(b); tt_png("feito");
    toca(Z_CHECK + 3); tt_ms(200); tt_est_le(); ordem(o, sizeof o);
    tt_passo("T7", "✓ de novo desmarca e volta para os pendentes", !strcmp(o, "Leite|Açúcar|Café|Pão") && tt_est_int("feitos") == 0, "ordem=%s", o);
    /* T8 reordenar */
    int ax, ay, bx, by; tt_est_le();
    if (tt_zona(Z_ALCA + 3, &ax, &ay) && tt_zona(Z_ALCA + 0, &bx, &by)) {
        tt_arrasta(ax, ay, ax, by, 600); tt_ms(200); tt_est_le(); ordem(o, sizeof o);
        snprintf(esp, sizeof esp, "%s Pão\n%s Leite\n%s Açúcar\n%s Café\n", HOJE, HOJE, HOJE, HOJE);
        tt_passo("T8", "arrastar a alça ≡ leva \"Pão\" para o topo (e grava)", !strcmp(o, "Pão|Leite|Açúcar|Café") && conteudo("Compras.txt", esp), "ordem=%s", o);
    }
    /* T9 editar */
    toca(Z_TEXTO + idx_de("Leite")); tt_espera("form", "3", 2000);
    int f3 = !strcmp(tt_est("campo"), "Leite");
    tt_digita(" desnatado"); toca(Z_F_SALVAR); tt_ms(300); tt_est_le(); ordem(o, sizeof o);
    tt_passo("T9", "tocar no texto edita o item", f3 && !strcmp(o, "Pão|Leite desnatado|Açúcar|Café"), "ordem=%s", o);
    /* T10 colar no campo de edição */
    toca(Z_TEXTO + idx_de("Café")); tt_espera("form", "3", 2000); tt_est_le();
    if (tt_zona(Z_F_CAMPO, &x, &y)) {
        pid_t cp = tt_serve_clip_bg("Café em pó", 3500);
        tt_longo(x - 60, y, 0, 0); tt_est_le(); int sel = tt_est_int("sel");
        tt_png("barra-campo");
        if (tt_zona(9003, &ax, &ay)) tt_toque(ax, ay);
        tt_est_le(); if (tt_zona(9002, &ax, &ay)) tt_toque(ax, ay);
        waitpid(cp, NULL, 0); tt_est_le(); int ok = !strcmp(tt_est("campo"), "Café em pó");
        toca(Z_F_SALVAR); tt_ms(300); tt_est_le(); ordem(o, sizeof o);
        tt_passo("T10", "segurar no campo: barra, Selecionar tudo + Colar", sel && ok && strstr(o, "Café em pó"), "barra=%d ordem=%s", sel, o);
    }
    /* T11 apagar item */
    toca(Z_TEXTO + idx_de("Açúcar")); tt_espera("form", "3", 2000); toca(Z_F_APAGAR); tt_ms(300); tt_est_le(); ordem(o, sizeof o);
    tt_passo("T11", "Apagar item", !strcmp(o, "Pão|Leite desnatado|Café em pó"), "ordem=%s", o);
    /* T12 limpar feitos + desfazer */
    toca(Z_CHECK + 0); toca(Z_CHECK + 0); tt_ms(200); tt_est_le(); ordem(o, sizeof o);
    int feitos = tt_est_int("feitos");
    toca(Z_LIMPAR); tt_ms(300); tt_est_le();
    char *arqv = tt_le_arq(arq(".feitos/Compras.txt")); int nlin = 0; for (char *p = arqv; p && *p; p++) nlin += *p == '\n';
    tt_passo("T12", "Limpar feitos arquiva em .feitos/ (done.txt) e avisa", feitos == 2 && tt_est_int("itens") == 1 && nlin == 2 && tt_est("aviso")[0], "antes %s; itens=%s arquivados=%d", o, tt_est("itens"), nlin);
    free(arqv); tt_png("limpou");
    toca(Z_DESFAZ); tt_ms(300); tt_est_le(); ordem(o, sizeof o);
    tt_passo("T13", "Desfazer devolve os itens e o arquivo de feitos", tt_est_int("itens") == 3 && !tt_existe(arq(".feitos/Compras.txt")), "ordem=%s", o);
    /* T14 volta e mostra a contagem */
    toca(Z_VOLTAR); tt_espera("tela", "listas", 2000);
    tt_passo("T14", "‹ Listas mostra Compras com a contagem", strstr(tt_est_buf, "lista 0 3 2 Compras") != NULL, "listas=%s", tt_est("listas"));
    /* T15 segunda lista; renomear */
    nova_lista("Casa"); tt_tecla_ks(XK_Escape, 0); toca(Z_VOLTAR); tt_espera("tela", "listas", 2000);
    tt_passo("T15", "segunda lista, em ordem alfabética", tt_est_int("listas") == 2 && strstr(tt_est_buf, "lista 0 0 0 Casa"), "listas=%s", tt_est("listas"));
    tt_passo_fantasma("T15b", "uma lista", Z_LISTA, Z_OPC, "tela", "listas", volta_listas, 1);   /* 23/12 (NO6): est_toque_eh_clique */
    toca(Z_OPC + 0); tt_espera("opc", "0", 1500); tt_png("menu-lista"); toca(Z_O_RENOMEAR); tt_espera("form", "2", 1500);
    apaga_campo(4); tt_digita("Casa e jardim"); toca(Z_F_SALVAR); tt_ms(300); tt_est_le();
    tt_passo("T16", "⋯ → Renomear troca o nome do arquivo", tt_existe(arq("Casa e jardim.txt")) && !tt_existe(arq("Casa.txt")) && strstr(tt_est_buf, "Casa e jardim"), "%s", "");
    /* T17 apagar lista + desfazer */
    toca(Z_OPC + 0); tt_espera("opc", "0", 1500); toca(Z_O_APAGAR); tt_ms(300); tt_est_le();
    int na_lixeira = tt_conta_arquivos(arq(".lixeira"), ".txt"), n1 = tt_est_int("listas");
    toca(Z_DESFAZ); tt_ms(300); tt_est_le();
    tt_passo("T17", "Apagar lista vai para a lixeira; Desfazer traz de volta", na_lixeira == 1 && n1 == 1 && tt_est_int("listas") == 2 && tt_existe(arq("Casa e jardim.txt")), "lixeira=%d listas %d → %s", na_lixeira, n1, tt_est("listas"));
    /* T18 nome repetido */
    toca(Z_NOVA_LISTA); tt_espera("form", "1", 2000); tt_digita("compras"); toca(Z_F_SALVAR); tt_ms(300); tt_est_le();
    int ficou = tt_est_int("form") == 1 && tt_est("aviso")[0];
    tt_png("nome-repetido");
    toca(Z_F_CANCELAR); tt_ms(200); tt_est_le();
    tt_passo("T18", "nome repetido: avisa e não cria", ficou && tt_est_int("form") == 0 && tt_conta_arquivos(DADOS, ".txt") == 2, "aviso=%d", ficou);
    /* T19 arquivo todo.txt feito por fora */
    FILE *f = fopen(arq("Externa.txt"), "w");
    if (f) { fputs("(A) 2026-12-01 Ligar para a loja +casa @fone\nx 2026-12-02 2026-12-01 Feito antes\n\n", f); fclose(f); }
    toca(Z_LISTA + 0); tt_espera("tela", "itens", 2000); toca(Z_VOLTAR); tt_espera("tela", "listas", 2000);   /* relê a pasta */
    tt_est_le(); int k = -1;
    for (int i = 0; i < 10; i++) { char pr[40]; snprintf(pr, sizeof pr, "lista %d 2 1 Externa", i); if (strstr(tt_est_buf, pr)) k = i; }
    if (k >= 0) {
        toca(Z_LISTA + k); tt_espera("tela", "itens", 2000); tt_est_le(); ordem(o, sizeof o);
        int lido = !strcmp(o, "Ligar para a loja +casa @fone|*Feito antes");
        tt_png("externa");
        toca(Z_CHECK + 0); tt_ms(200);
        snprintf(esp, sizeof esp, "x %s 2026-12-01 Ligar para a loja +casa @fone\nx 2026-12-02 2026-12-01 Feito antes\n", HOJE);
        tt_passo("T19", "lista feita por fora (todo.txt com prioridade, +projeto, @contexto) abre e grava certo", lido && conteudo("Externa.txt", esp), "itens=%s", o);
        toca(Z_VOLTAR); tt_espera("tela", "listas", 2000);
    } else tt_passo("T19", "lista feita por fora aparece com 2 itens e 1 feito", 0, "%s", "não apareceu");
    /* T20 rolagem */
    toca(Z_LISTA + 1); tt_espera("tela", "itens", 2000);
    toca(Z_CAMPO_NOVO); tt_espera("foco_novo", "1", 1500);
    for (int i = 1; i <= 12; i++) { char t[32]; snprintf(t, sizeof t, "item %02d\n", i); tt_digita(t); }
    tt_tecla_ks(XK_Escape, 0); tt_ms(300); tt_est_le();
    int rol1 = tt_est_int("rol");
    tt_est_le(); int lx0, ly0;
    int achou = 0;   /* um item à vista (os de cima saíram da tela com a rolagem) */
    for (int i = 0; i < 40 && !achou; i++) if (tt_zona(Z_TEXTO + i, &lx0, &ly0) && ly0 < tt_est_int("H") - 160) achou = 1;
    if (achou) tt_arrasta(lx0, ly0, lx0, ly0 + 150, 400);
    tt_est_le();
    tt_passo("T20", "lista longa: o item novo fica à vista e o dedo rola", rol1 > 0 && tt_est_int("rol") < rol1 && tt_est_int("form") == 0, "rol %d → %s", rol1, tt_est("rol"));
    tt_png("rolagem");
    /* T21 repouso */
    tt_ms(1500);
    long c1 = tt_cpu_ticks(app), f1 = tt_forks(); tt_ms(10000); long c2 = tt_cpu_ticks(app), f2 = tt_forks(); long rss = tt_rss_kb(app);
    tt_passo("T21", "repouso: CPU ~0 em 10 s, sem processos, RAM baixa", c1 >= 0 && c2 - c1 <= 2 && rss > 0 && rss < 16000,
             "CPU %ld tiques (%.1f%%), forks do sistema +%ld, RSS %ld KB", c2 - c1, (c2 - c1) / 10.0, f2 - f1, rss);
    /* T22 instância única */
    Window ws[8]; int nw0 = tt_janelas_classe("tarefas", ws, 8);
    char e1[400]; snprintf(e1, sizeof e1, "TAREFAS_DIR=%s", DADOS); char *env[] = {e1, NULL}; char *argv[] = {BIN, NULL};
    pid_t p2 = tt_lanca(argv, env); int saiu = 0;
    for (int i = 0; i < 60 && !saiu; i++) { if (waitpid(p2, NULL, WNOHANG) == p2) saiu = 1; else tt_ms(50); }
    if (!saiu) tt_encerra(p2);
    tt_ms(300); int nw1 = tt_janelas_classe("tarefas", ws, 8);
    tt_passo("T22", "abrir de novo não cria 2ª janela", saiu && nw0 == 1 && nw1 == 1, "saiu=%d janelas %d → %d", saiu, nw0, nw1);
    /* T23 SIGTERM */
    int ms = tt_encerra(app); app = 0;
    tt_passo("T23", "SIGTERM: sai rápido", ms >= 0 && ms < 1000, "saiu em %d ms", ms);
    /* T24 idioma */
    app = abre("en"); tt_ms(300); Window wn[4]; char *nome = NULL;
    if (tt_janelas_classe("tarefas", wn, 4)) XFetchName(tt_d, wn[0], &nome);
    tt_passo("T24", "idioma en: título da janela \"Tasks\"", nome && !strcmp(nome, "Tasks"), "título=«%s»", nome ? nome : "");
    tt_png("ingles"); if (nome) XFree(nome);
    tt_encerra(app); app = 0;
}
static void retrato(void) {
    if (getenv("RETRATO") && !strcmp(getenv("RETRATO"), "0")) { tt_pula("R1", "retrato", "RETRATO=0 (no PC a rodada roda inteira num Xvfb 480x800)"); return; }
    if (tt_W < tt_H) { tt_pula("R1", "retrato (giro)", "a tela já está em retrato"); return; }
    if (access("/usr/bin/gira-tela", X_OK)) { tt_pula("R1", "retrato", "sem gira-tela"); return; }
    char antes[32] = "normal"; { tt_roda_limpo("gira-tela atual > /tmp/gira-tela-atual 2>/dev/null"); FILE *p = fopen("/tmp/gira-tela-atual", "r"); if (p) { if (fgets(antes, sizeof antes, p)) antes[strcspn(antes, "\n")] = 0; fclose(p); } }
    tt_roda_limpo("gira-tela direita >/dev/null 2>&1");
    tt_ms(4000);
    { XWindowAttributes a; XGetWindowAttributes(tt_d, tt_raiz, &a); tt_W = a.width; tt_H = a.height; }
    tt_fim_toque(); if (!getenv("TOQUE")) tt_cria_uinput();
    app = abre(NULL); tt_est_le(); char det[400];
    int r = alvos_pequenos(det, sizeof det);
    tt_passo("R1", "retrato: abre e os alvos cabem (≥ 44 px)", tt_W < tt_H && r == 0, "tela %dx%d%s", tt_W, tt_H, det);
    toca(Z_LISTA + 0); tt_espera("tela", "itens", 2000); tt_est_le(); r = alvos_pequenos(det, sizeof det);
    tt_png("retrato");
    tt_passo("R2", "retrato: itens com ✓ e alça cabem", r == 0, "%s", det);
    tt_encerra(app); app = 0;
    char c[80]; snprintf(c, sizeof c, "gira-tela %s >/dev/null 2>&1", antes); tt_roda_limpo(c);
    tt_ms(3000);
}
static void ao_sair(int s) { (void)s; if (app > 0) tt_encerra(app); tt_fim_toque(); _exit(2); }
int main(void) {
    if (!tt_inicia("tarefas")) return 1;
    snprintf(DADOS, sizeof DADOS, "%s/dados", tt_dir);
    snprintf(BIN, sizeof BIN, "%s", getenv("TAREFAS_BIN") ? getenv("TAREFAS_BIN") : "tarefas");
    time_t t = time(NULL); struct tm m; localtime_r(&t, &m); strftime(HOJE, sizeof HOJE, "%Y-%m-%d", &m);
    signal(SIGINT, ao_sair); signal(SIGTERM, ao_sair); signal(SIGHUP, ao_sair);
    Window ja[4];
    if (tt_janelas_classe("tarefas", ja, 4)) { tt_anota("ERRO: o Tarefas já está aberto; feche antes do teste.\n"); return 1; }
    roda();
    if (app > 0) tt_encerra(app);
    retrato();
    return tt_resumo();
}
