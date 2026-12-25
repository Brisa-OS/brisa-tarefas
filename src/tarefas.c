/*
 * tarefas — Brisa Tarefas (C2 do docs/28, 21/12/2026): listas de tarefas e de compras para o tablet.
 *   - várias listas (cada uma é /root/Tarefas/<Nome>.txt no formato todo.txt: abre em qualquer editor e em apps
 *     todo.txt do celular); itens com ✓ grande; o feito desce para o fim (os pendentes ficam em cima);
 *   - reordenar arrastando a alça ≡; tocar no texto edita (ou apaga) o item;
 *   - "Limpar feitos" arquiva os feitos em /root/Tarefas/.feitos/<Nome>.txt (o done.txt do todo.txt), com Desfazer;
 *   - apagar uma lista manda para /root/Tarefas/.lixeira/ (com Desfazer).
 * Formato da linha (todo.txt): "x 2026-12-21 2026-12-20 texto" (feito: conclusão e criação) ou "(A) 2026-12-20 texto"
 * (pendente: prioridade opcional e criação). +projeto e @contexto ficam no texto, como estão.
 * Leveza: grava só ao soltar/confirmar (arquivo pequeno, troca atômica); sem temporizador; desenho em buffer duplo.
 * Teste: TAREFAS_DIR=<pasta> e TAREFAS_ESTADO=<arquivo> (estado + zonas a cada desenho; usado pelo tarefas-teste).
 * Prévia no PC: TAREFAS_PNG=saida.png TAREFAS_TELA=0|1 [TAREFAS_W/H].
 */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <cairo/cairo-xlib.h>
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <sys/select.h>
#include <time.h>
#include "estacao.h"
#include "idioma.h"
#include "texto-util.h"

static Display *d; static Window win; static int W = 800, H = 451, scr;
static cairo_surface_t *sup; static cairo_t *cr;
static char DIRT[400], FEITOS[420], LIXO[420];
static volatile sig_atomic_t sair;

enum { Z_NOVA_LISTA = 1, Z_VOLTAR, Z_LIMPAR, Z_CAMPO_NOVO, Z_ADD, Z_DESFAZ,
       Z_F_CAMPO = 20, Z_F_SALVAR, Z_F_CANCELAR, Z_F_APAGAR,
       Z_O_RENOMEAR = 30, Z_O_APAGAR, Z_O_CANCELAR, Z_LISTA_AREA = 90,
       Z_LISTA = 100, Z_OPC = 300, Z_CHECK = 500, Z_TEXTO = 1600, Z_ALCA = 2700 };

/* ---- listas ---- */
typedef struct { char nome[128]; int total, feitos; } Lista;
static Lista *ls; static int nls, lcap;
/* ---- itens da lista aberta ---- */
typedef struct { char txt[400]; char prio; char criado[11], feito_em[11]; int feito; } Item;
static Item *it; static int nit, icap;
static Item *desf_it; static int desf_n; static long desf_tam = -1;   /* Desfazer do "Limpar feitos" */
static char desf_lista_de[600], desf_lista_para[600];               /* Desfazer do "Apagar lista" */
static char aberta[128];                                           /* nome da lista aberta */
enum { T_LISTAS, T_ITENS };
static int tela = T_LISTAS;
static double rol;
static char aviso[200]; static int aviso_desfaz;   /* 1 = itens; 2 = lista */
/* formulário (overlay): nova lista, renomear lista, editar item */
enum { F_NADA, F_NOVA_LISTA, F_RENOMEAR, F_ITEM };
static int form, form_alvo; static char campo[400];
static int foco_novo; static char novo[400];        /* campo "Novo item" */
static int opc = -1;                                 /* menu ⋯ da lista */
static int teclado_vis;
static int arr = -1; static double arr_y, arr_off;   /* reordenar: item arrastado */
static int seguir_fim;                               /* rolar até o último pendente (depois de acrescentar) */

static void teclado(int sim) {
    if (sim == teclado_vis) return;
    teclado_vis = sim;
    if (d) { if (sim) est_foca(d, win); est_executa(sim ? "teclado mostrar" : "teclado esconder"); }
}
static void hoje(char *o) { time_t t = time(NULL); struct tm m; localtime_r(&t, &m); strftime(o, 11, "%Y-%m-%d", &m); }
static int eh_data(const char *p) {
    for (int i = 0; i < 10; i++) { if (i == 4 || i == 7) { if (p[i] != '-') return 0; } else if (p[i] < '0' || p[i] > '9') return 0; }
    return p[10] == ' ' || p[10] == 0;
}
static void caminho(const char *pasta, const char *nome, char *o, size_t n) { snprintf(o, n, "%s/%s.txt", pasta, nome); }

/* ---------------------------------------------------------------- todo.txt */
static void parse(const char *l, Item *x) {
    memset(x, 0, sizeof *x);
    const char *p = l;
    if (p[0] == 'x' && p[1] == ' ') {
        x->feito = 1; p += 2;
        if (eh_data(p)) { memcpy(x->feito_em, p, 10); p += 10; while (*p == ' ') p++; }
        if (eh_data(p)) { memcpy(x->criado, p, 10); p += 10; while (*p == ' ') p++; }
    } else {
        if (p[0] == '(' && p[1] >= 'A' && p[1] <= 'Z' && p[2] == ')' && p[3] == ' ') { x->prio = p[1]; p += 4; }
        if (eh_data(p)) { memcpy(x->criado, p, 10); p += 10; while (*p == ' ') p++; }
    }
    snprintf(x->txt, sizeof x->txt, "%s", p);
}
static int linha(const Item *x, char *o, size_t n) {
    if (x->feito) return snprintf(o, n, "x %s %s%s%s\n", x->feito_em[0] ? x->feito_em : "0000-00-00", x->criado, x->criado[0] ? " " : "", x->txt);
    char pr[6] = ""; if (x->prio) snprintf(pr, sizeof pr, "(%c) ", x->prio);
    return snprintf(o, n, "%s%s%s%s\n", pr, x->criado, x->criado[0] ? " " : "", x->txt);
}
static void conta(const char *arq, int *total, int *feitos) {
    *total = *feitos = 0; FILE *f = fopen(arq, "r"); char l[600];
    while (f && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0; if (!l[0]) continue;
        (*total)++; if (l[0] == 'x' && l[1] == ' ') (*feitos)++;
    }
    if (f) fclose(f);
}
static int cmp_lista(const void *a, const void *b) {
    char x[160], y[160]; tu_dobra(((const Lista *)a)->nome, x, sizeof x); tu_dobra(((const Lista *)b)->nome, y, sizeof y); return strcmp(x, y);
}
static void carrega_listas(void) {
    nls = 0; DIR *dd = opendir(DIRT); struct dirent *e;
    while (dd && (e = readdir(dd))) {
        size_t l = strlen(e->d_name);
        if (e->d_name[0] == '.' || l < 5 || strcmp(e->d_name + l - 4, ".txt") || l - 4 >= sizeof ls[0].nome) continue;
        if (nls == lcap) { lcap = lcap ? lcap * 2 : 32; ls = realloc(ls, sizeof *ls * lcap); }
        Lista *x = &ls[nls]; snprintf(x->nome, sizeof x->nome, "%.*s", (int)(l - 4), e->d_name);
        char a[600]; caminho(DIRT, x->nome, a, sizeof a); conta(a, &x->total, &x->feitos); nls++;
    }
    if (dd) closedir(dd);
    qsort(ls, nls, sizeof *ls, cmp_lista);
}
static void poe_item(const Item *x, int pos) {
    if (nit == icap) { icap = icap ? icap * 2 : 64; it = realloc(it, sizeof *it * icap); }
    if (pos < 0 || pos > nit) pos = nit;
    memmove(it + pos + 1, it + pos, sizeof *it * (nit - pos)); it[pos] = *x; nit++;
}
static void tira_item(int i) { if (i < 0 || i >= nit) return; memmove(it + i, it + i + 1, sizeof *it * (nit - i - 1)); nit--; }
static void carrega_itens(void) {
    nit = 0; char a[600]; caminho(DIRT, aberta, a, sizeof a);
    FILE *f = fopen(a, "r"); char l[600];
    while (f && fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0; if (!l[0]) continue;
        Item x; parse(l, &x); poe_item(&x, -1);
    }
    if (f) fclose(f);
}
static int grava_itens(void) {
    size_t cap = 1024 + (size_t)nit * 440, n = 0; char *b = malloc(cap); if (!b) return -1;
    for (int i = 0; i < nit; i++) n += linha(&it[i], b + n, cap - n);
    char a[600]; caminho(DIRT, aberta, a, sizeof a); tu_mkdir_p(DIRT);
    int r = tu_grava(a, b, n); free(b);
    if (r) snprintf(aviso, sizeof aviso, _("Não consegui salvar: %s"), strerror(errno));
    return r;
}
static int pendentes(void) { int k = 0; while (k < nit && !it[k].feito) k++; return k; }   /* fim do bloco de cima */
static int n_feitos(void) { int k = 0; for (int i = 0; i < nit; i++) k += it[i].feito; return k; }

/* ---------------------------------------------------------------- ações */
static void abre_lista(const char *nome) {
    snprintf(aberta, sizeof aberta, "%s", nome); carrega_itens(); tela = T_ITENS; rol = 0; aviso[0] = 0; aviso_desfaz = 0;
    foco_novo = 0; novo[0] = 0; teclado(0);
}
static void volta(void) {
    foco_novo = 0; teclado(0); tela = T_LISTAS; rol = 0; carrega_listas();
    if (aviso_desfaz == 1) { aviso[0] = 0; aviso_desfaz = 0; }
}
static void acrescenta(void) {
    char *s = novo; while (*s == ' ') s++;
    if (!*s) return;
    Item x; memset(&x, 0, sizeof x); hoje(x.criado); snprintf(x.txt, sizeof x.txt, "%s", s);
    for (char *p = x.txt; *p; p++) if (*p == '\n' || *p == '\r') *p = ' ';
    poe_item(&x, pendentes()); grava_itens(); novo[0] = 0; est_mt.tudo = 0; seguir_fim = 1;
}
static void alterna(int i) {
    if (i < 0 || i >= nit) return;
    Item x = it[i]; tira_item(i);
    x.feito = !x.feito;
    if (x.feito) { hoje(x.feito_em); poe_item(&x, pendentes()); }   /* desce: 1º dos feitos */
    else { x.feito_em[0] = 0; poe_item(&x, pendentes()); }          /* sobe: último dos pendentes */
    grava_itens();
}
static void move_item(int de, int para) {
    if (de < 0 || de >= nit) return;
    if (para < 0) para = 0;
    if (para >= nit) para = nit - 1;
    if (de == para) return;
    Item x = it[de]; tira_item(de); poe_item(&x, para); grava_itens();
}
static void limpa_feitos(void) {
    int nf = n_feitos(); if (!nf) return;
    free(desf_it); desf_it = malloc(sizeof *it * (nit + 1)); memcpy(desf_it, it, sizeof *it * nit); desf_n = nit;
    char a[600]; caminho(FEITOS, aberta, a, sizeof a); tu_mkdir_p(FEITOS);
    struct stat st; desf_tam = stat(a, &st) == 0 ? (long)st.st_size : 0;
    FILE *f = fopen(a, "a");
    for (int i = 0; i < nit; ) {
        if (it[i].feito) { char l[600]; linha(&it[i], l, sizeof l); if (f) fputs(l, f); tira_item(i); }
        else i++;
    }
    if (f) fclose(f);
    grava_itens();
    snprintf(aviso, sizeof aviso, _n("%d item feito arquivado.", "%d itens feitos arquivados.", nf), nf); aviso_desfaz = 1;
}
static void desfaz(void) {
    if (aviso_desfaz == 1 && desf_it && tela == T_ITENS) {
        nit = 0; for (int i = 0; i < desf_n; i++) poe_item(&desf_it[i], -1);
        grava_itens();
        char a[600]; caminho(FEITOS, aberta, a, sizeof a);
        if (desf_tam == 0) unlink(a); else if (desf_tam > 0 && truncate(a, desf_tam)) {}
        free(desf_it); desf_it = NULL; desf_tam = -1;
        snprintf(aviso, sizeof aviso, _("Itens de volta."));
    } else if (aviso_desfaz == 2 && desf_lista_de[0]) {
        if (!tu_existe(desf_lista_para) && rename(desf_lista_de, desf_lista_para) == 0) snprintf(aviso, sizeof aviso, _("Lista de volta."));
        desf_lista_de[0] = 0; carrega_listas();
    }
    aviso_desfaz = 0;
}
static void apaga_lista(int i) {
    if (i < 0 || i >= nls) return;
    char de[600], para[600], base[160]; caminho(DIRT, ls[i].nome, de, sizeof de); tu_mkdir_p(LIXO);
    for (int k = 1; k < 1000; k++) {
        if (k == 1) snprintf(base, sizeof base, "%s", ls[i].nome); else snprintf(base, sizeof base, "%s (%d)", ls[i].nome, k);
        caminho(LIXO, base, para, sizeof para); if (!tu_existe(para)) break;
    }
    if (rename(de, para) == 0) {
        snprintf(desf_lista_de, sizeof desf_lista_de, "%s", para); snprintf(desf_lista_para, sizeof desf_lista_para, "%s", de);
        snprintf(aviso, sizeof aviso, _("Lista \"%s\" movida para a lixeira."), ls[i].nome); aviso_desfaz = 2;
    }
    carrega_listas();
}
/* confirma o formulário; devolve 1 se fechou */
static int confirma_form(void) {
    char nome[128];
    if (form == F_ITEM) {
        char *s = campo; while (*s == ' ') s++;
        if (!*s) return 0;
        if (form_alvo >= 0 && form_alvo < nit) { snprintf(it[form_alvo].txt, sizeof it[0].txt, "%s", s); grava_itens(); }
        return 1;
    }
    tu_nome_arquivo(campo, nome, sizeof nome, "");
    if (!nome[0]) { snprintf(aviso, sizeof aviso, _("Escreva o nome da lista.")); return 0; }
    char a[600]; caminho(DIRT, nome, a, sizeof a);
    int repete = 0; char d1[160], d2[160]; tu_dobra(nome, d1, sizeof d1);   /* "compras" = "Compras" (o cartão/SMB não separa) */
    for (int i = 0; i < nls; i++) { tu_dobra(ls[i].nome, d2, sizeof d2); if (!strcmp(d1, d2) && !(form == F_RENOMEAR && i == form_alvo)) repete = 1; }
    if (form == F_NOVA_LISTA) {
        if (repete || tu_existe(a)) { snprintf(aviso, sizeof aviso, _("Já existe uma lista com esse nome.")); return 0; }
        tu_mkdir_p(DIRT);
        if (tu_grava(a, "", 0)) { snprintf(aviso, sizeof aviso, _("Não consegui criar: %s"), strerror(errno)); return 0; }
        aviso[0] = 0; abre_lista(nome); foco_novo = 1; teclado(1);   /* já pronto para escrever o 1º item */
        return 1;
    }
    if (form == F_RENOMEAR && form_alvo >= 0 && form_alvo < nls) {
        if (!strcmp(nome, ls[form_alvo].nome)) return 1;
        if (repete || (tu_existe(a) && strcasecmp(nome, ls[form_alvo].nome))) { snprintf(aviso, sizeof aviso, _("Já existe uma lista com esse nome.")); return 0; }
        char de[600]; caminho(DIRT, ls[form_alvo].nome, de, sizeof de);
        if (rename(de, a)) { snprintf(aviso, sizeof aviso, _("Não consegui renomear: %s"), strerror(errno)); return 0; }
        char fd[600], fp[600]; caminho(FEITOS, ls[form_alvo].nome, fd, sizeof fd); caminho(FEITOS, nome, fp, sizeof fp);
        if (tu_existe(fd) && !tu_existe(fp)) rename(fd, fp);
        aviso[0] = 0; carrega_listas(); return 1;
    }
    return 1;
}
static void abre_form(int f, int alvo, const char *ini) {
    form = f; form_alvo = alvo; snprintf(campo, sizeof campo, "%s", ini ? ini : ""); est_mt.tudo = 0; est_mt.aberto = 0;
    foco_novo = 0; opc = -1; aviso[0] = 0; aviso_desfaz = 0; teclado_vis = 0; teclado(1);
}
static void fecha_form(void) { form = F_NADA; est_mt.tudo = 0; est_mt.aberto = 0; if (!foco_novo) teclado(0); }

/* ---------------------------------------------------------------- desenho */
static void campo_txt(double x, double y, double w, double h, const char *v, const char *dica, int foco, int id) {
    est_campo(cr, x, y, w, h, 0, NULL);   /* C98: branco afundado na Clássica */
    if (foco) { est_cor(cr, T.destaque, 1); cairo_set_line_width(cr, 2.5); est_ret(cr, x + 1.5, y + 1.5, w - 3, h - 3, 13); cairo_stroke(cr); }
    if (!v[0] && !foco) { est_cor(cr, T.texto2, 0.8); est_rotulo(cr, dica, x + 16, y + h / 2 + 6, w - 32, 16, 0, 0); }
    else {
        if (foco) est_mt_campo(cr, v, NULL, x + 16, y + h / 2 + 6, 17, w - 36, y + 10, h - 20);
        est_cor(cr, T.texto, 1); EST_TEXTO_RESPONSIVO = 0; double lw = est_texto(cr, v, x + 16, y + h / 2 + 6, 17, 0, 0, w - 36); EST_TEXTO_RESPONSIVO = 1;   /* campo em edição: encolhe, sem "…" */
        if (foco && !est_mt.tudo) { est_cor(cr, T.destaque, 1); cairo_rectangle(cr, x + 18 + lw, y + 11, 2, h - 22); cairo_fill(cr); }
    }
    zona(x, y, w, h, id);
}
static void check(double cx, double cy, double r, int feito) {
    if (feito) { est_cor(cr, T.ok, 1); cairo_arc(cr, cx, cy, r, 0, 2 * M_PI); cairo_fill(cr); est_glifo(cr, "check", cx, cy, r * 1.25, "#ffffff", 1); }
    else { est_cor(cr, T.texto2, 0.85); cairo_set_line_width(cr, 2.6); cairo_arc(cr, cx, cy, r - 1.3, 0, 2 * M_PI); cairo_stroke(cr); }
}
/* zona de item da lista recortada à área visível (21/12): o cartão meio coberto pelo teclado/rodapé registrava a zona
   inteira (o toque na parte coberta caía em outro lugar) */
static double zc0 = -1e9, zc1 = 1e9;
static void zona_l(double x, double y, double w, double h, int id) {
    double a = y > zc0 ? y : zc0, b = y + h < zc1 ? y + h : zc1;
    if (b - a >= 16) zona(x, a, w, b - a, id);
}
static double topo_area, IH = 62;
static void desenha_item(int i, double y, int flutua) {
    double m = 10, h = IH - 6;
    Item *x = &it[i];
    if (flutua) { est_cor(cr, "#000000", 0.25); est_ret(cr, m + 3, y + 6, W - 2 * m, h, 14); cairo_fill(cr); }
    est_cartao(cr, m, y, W - 2 * m, h, flutua);
    check(m + 34, y + h / 2, 19, x->feito);
    double tx0 = m + 66, tw = W - 2 * m - 66 - 62;
    est_cor(cr, x->feito ? T.texto2 : T.texto, x->feito ? 0.75 : 1);
    double lw = est_rotulo(cr, x->txt, tx0, y + h / 2 + 6, tw, 17, 0, 0);
    if (x->feito) { cairo_set_line_width(cr, 1.6); cairo_move_to(cr, tx0, y + h / 2); cairo_line_to(cr, tx0 + lw, y + h / 2); cairo_stroke(cr); }
    if (x->prio && !x->feito) { est_cor(cr, T.perigo, 1); est_rotulo(cr, (char[]){x->prio, 0}, tx0 + lw + 10, y + h / 2 + 6, 30, 13, 1, 0); }
    /* alça ≡ */
    double ax = W - m - 32;
    est_cor(cr, T.texto2, 0.7); cairo_set_line_width(cr, 2.4); cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    for (int k = -1; k <= 1; k++) { cairo_move_to(cr, ax - 11, y + h / 2 + k * 7); cairo_line_to(cr, ax + 11, y + h / 2 + k * 7); }
    cairo_stroke(cr);
    if (!flutua) {
        zona_l(m, y, 64, h, Z_CHECK + i);
        zona_l(m + 64, y, W - 2 * m - 64 - 60, h, Z_TEXTO + i);
        zona_l(W - m - 60, y, 60, h, Z_ALCA + i);
    }
}
static void barra_aviso(double ay, double ah) {
    double m = 10;
    est_cartao(cr, m, ay, W - 2 * m, ah, 0);
    int dz = aviso_desfaz != 0;
    est_cor(cr, T.texto, 1); est_rotulo(cr, aviso, m + 16, ay + ah / 2 + 6, W - 2 * m - (dz ? 170 : 32), 14.5, 0, 0);
    if (dz) { est_pilula(cr, W - m - 150, ay + 5, 140, ah - 10, _("Desfazer"), T.destaque, 1, 15); zona(W - m - 150, ay, 140, ah, Z_DESFAZ); }
}
static void desenha_listas(void) {
    double m = 10, bh = 48, y = 8;
    est_cor(cr, T.barra, 1); cairo_rectangle(cr, 0, 0, W, bh + 16); cairo_fill(cr);
    est_cor(cr, T.barra_txt, 1); est_rotulo(cr, _("Minhas listas"), m + 8, y + bh / 2 + 7, W - 230, 19, 1, 0);
    double nw = W < 600 ? 150 : 180;
    est_pilula(cr, W - m - nw, y, nw, bh, _("+ Nova lista"), T.destaque, 0, 15); zona(W - m - nw, y, nw, bh, Z_NOVA_LISTA);
    y = bh + 16 + 8; topo_area = y;
    double pe = aviso[0] ? 58 : 0, area = H - y - pe, ih = 78;
    double maxrol = nls * ih - area + 8; if (maxrol < 0) maxrol = 0;
    if (rol > maxrol) rol = maxrol;
    if (rol < 0) rol = 0;
    zona(0, y, W, area, Z_LISTA_AREA); zc0 = y; zc1 = y + area;
    cairo_save(cr); cairo_rectangle(cr, 0, y, W, area); cairo_clip(cr);
    if (!nls) {
        est_cor(cr, T.texto2, 1);
        est_rotulo(cr, _("Nenhuma lista ainda."), W / 2.0, y + 60, W - 40, 17, 1, 1);
        est_rotulo(cr, _("Toque em \"+ Nova lista\" (ex.: Compras, Casa, Trabalho)."), W / 2.0, y + 88, W - 40, 14, 0, 1);
    }
    for (int i = 0; i < nls; i++) {
        double iy = y + i * ih - rol; if (iy + ih < y || iy > y + area) continue;
        Lista *x = &ls[i];
        est_cartao(cr, m, iy, W - 2 * m, ih - 8, 0);
        est_cor(cr, T.texto, 1); est_rotulo(cr, x->nome, m + 18, iy + 30, W - 2 * m - 200, 17.5, 1, 0);
        char c[64];
        if (!x->total) snprintf(c, sizeof c, "%s", _("vazia"));
        else if (x->feitos == x->total) snprintf(c, sizeof c, _("tudo feito (%d)"), x->total);
        else snprintf(c, sizeof c, _n("%d pendente", "%d pendentes", x->total - x->feitos), x->total - x->feitos);
        est_cor(cr, x->feitos == x->total && x->total ? T.ok : T.texto2, 1); est_rotulo(cr, c, m + 18, iy + 54, W - 2 * m - 200, 13.5, 0, 0);
        if (x->total) {   /* barra de progresso */
            double bw = W < 600 ? 90 : 150, bx = W - m - 70 - bw, by = iy + (ih - 8) / 2 - 4;
            est_cor(cr, T.texto2, 0.2); est_ret(cr, bx, by, bw, 8, 4); cairo_fill(cr);
            if (x->feitos) { est_cor(cr, T.ok, 1); est_ret(cr, bx, by, bw * x->feitos / x->total, 8, 4); cairo_fill(cr); }
        }
        est_glifo(cr, "pontos", W - m - 34, iy + (ih - 8) / 2, 24, T.texto2, 1);
        zona_l(m, iy, W - 2 * m - 64, ih - 8, Z_LISTA + i);
        zona_l(W - m - 64, iy, 64, ih - 8, Z_OPC + i);
    }
    cairo_restore(cr);
    if (aviso[0]) barra_aviso(H - pe + 4, pe - 12);
    if (opc >= 0 && opc < nls) {
        cairo_rectangle(cr, 0, 0, W, H); cairo_set_source_rgba(cr, 0, 0, 0, 0.5); cairo_fill(cr);
        zonas_limpa();
        double cw = W - 40 < 480 ? W - 40 : 480, chh = 3 * 66 + 70, cx = (W - cw) / 2, cy = (H - chh) / 2;
        if (cy < 4) cy = 4;
        est_cartao(cr, cx, cy, cw, chh, 0);
        est_cor(cr, T.texto, 1); est_rotulo(cr, ls[opc].nome, cx + 20, cy + 38, cw - 40, 18, 1, 0);
        double by = cy + 62;
        est_botao(cr, cx + 16, by, cw - 32, 56, _("Renomear"), T.destaque, 16); zona(cx + 16, by, cw - 32, 56, Z_O_RENOMEAR); by += 66;
        est_botao(cr, cx + 16, by, cw - 32, 56, _("Apagar lista"), T.perigo, 16); zona(cx + 16, by, cw - 32, 56, Z_O_APAGAR); by += 66;
        est_botao(cr, cx + 16, by, cw - 32, 56, _("Cancelar"), T.texto2, 16); zona(cx + 16, by, cw - 32, 56, Z_O_CANCELAR);
    }
}
static void desenha_itens(void) {
    double m = 10, bh = 48, y = 8;
    est_cor(cr, T.barra, 1); cairo_rectangle(cr, 0, 0, W, bh + 16); cairo_fill(cr);
    double vw = W < 600 ? 110 : 128;
    est_pilula(cr, m, y, vw, bh, _("‹ Listas"), "#ffffff", 1, 15); zona(m, y, vw, bh, Z_VOLTAR);
    int nf = n_feitos(); double lw = 0;
    if (nf) {
        char t[64]; snprintf(t, sizeof t, W < 600 ? _("Limpar (%d)") : _("Limpar feitos (%d)"), nf);
        lw = W < 600 ? 130 : 200;
        est_pilula(cr, W - m - lw, y, lw, bh, t, T.ok, 0, 14); zona(W - m - lw, y, lw, bh, Z_LIMPAR);
    }
    est_cor(cr, T.barra_txt, 1); est_rotulo(cr, aberta, m + vw + 14, y + bh / 2 + 7, W - 2 * m - vw - lw - 28, 18, 1, 0);
    /* novo item */
    y = bh + 16 + 8;
    double aw = 60, fw = W - 2 * m - aw - 8;
    campo_txt(m, y, fw, 52, novo, _("Novo item…"), foco_novo, Z_CAMPO_NOVO);
    est_ret(cr, m + fw + 8, y, aw, 52, 14); est_cor(cr, novo[0] ? T.destaque : T.lateral, 1); cairo_fill(cr);
    est_cor(cr, novo[0] ? "#ffffff" : T.texto2, 1); cairo_set_line_width(cr, 3.2); cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    double px = m + fw + 8 + aw / 2, py = y + 26;
    cairo_move_to(cr, px - 11, py); cairo_line_to(cr, px + 11, py); cairo_move_to(cr, px, py - 11); cairo_line_to(cr, px, py + 11); cairo_stroke(cr);
    zona(m + fw + 8, y, aw, 52, Z_ADD);
    y += 60; topo_area = y;
    double pe = aviso[0] ? 58 : 0, area = H - y - pe;
    double maxrol = nit * IH - area + 6; if (maxrol < 0) maxrol = 0;
    if (seguir_fim) {   /* o item novo (último pendente) à vista */
        double iy = (pendentes() - 1) * IH;
        if (iy + IH > rol + area) rol = iy + IH - area + 6;
        if (iy < rol) rol = iy;
        seguir_fim = 0;
    }
    if (rol > maxrol) rol = maxrol;
    if (rol < 0) rol = 0;
    zona(0, y, W, area, Z_LISTA_AREA); zc0 = y; zc1 = y + area;
    cairo_save(cr); cairo_rectangle(cr, 0, y, W, area); cairo_clip(cr);
    if (!nit) { est_cor(cr, T.texto2, 1); est_rotulo(cr, _("Lista vazia. Escreva um item acima e toque em +."), W / 2.0, y + 50, W - 40, 15, 0, 1); }
    int alvo_arr = -1;
    if (arr >= 0) { alvo_arr = (int)floor((arr_y - arr_off - y + rol + IH / 2) / IH); if (alvo_arr < 0) alvo_arr = 0; if (alvo_arr >= nit) alvo_arr = nit - 1; }
    for (int i = 0, pos = 0; i < nit; i++) {
        if (i == arr) continue;
        if (pos == alvo_arr) pos++;   /* espaço para o arrastado */
        double iy = y + pos * IH - rol; pos++;
        if (iy + IH < y || iy > y + area) continue;
        desenha_item(i, iy, 0);
    }
    if (arr >= 0 && arr < nit) desenha_item(arr, arr_y - arr_off, 1);
    cairo_restore(cr);
    if (aviso[0]) barra_aviso(H - pe + 4, pe - 12);
}
static void desenha_form(void) {
    cairo_rectangle(cr, 0, 0, W, H); cairo_set_source_rgba(cr, 0, 0, 0, 0.5); cairo_fill(cr);
    zonas_limpa();
    double m = 12, cw = W - 2 * m, cy = 8, nb = form == F_ITEM ? 3 : 2, chh = 44 + 60 + 12 + 58 + 16 + (aviso[0] ? 26 : 0);
    est_cartao(cr, m, cy, cw, chh, 0);
    const char *tit = form == F_NOVA_LISTA ? _("Nova lista") : form == F_RENOMEAR ? _("Renomear lista") : _("Editar item");
    est_cor(cr, T.texto, 1); est_rotulo(cr, tit, m + 18, cy + 30, cw - 36, 17, 1, 0);
    campo_txt(m + 14, cy + 44, cw - 28, 58, campo, form == F_ITEM ? _("Texto do item") : _("Nome da lista"), 1, Z_F_CAMPO);
    double by = cy + 44 + 60 + 12, bw = (cw - 28 - (nb - 1) * 10) / nb, bx = m + 14;
    est_botao(cr, bx, by, bw, 54, form == F_NOVA_LISTA ? _("Criar") : _("Salvar"), T.ok, 16); zona(bx, by, bw, 54, Z_F_SALVAR); bx += bw + 10;
    if (form == F_ITEM) { est_botao(cr, bx, by, bw, 54, _("Apagar item"), T.perigo, 15); zona(bx, by, bw, 54, Z_F_APAGAR); bx += bw + 10; }
    est_botao(cr, bx, by, bw, 54, _("Cancelar"), T.texto2, 16); zona(bx, by, bw, 54, Z_F_CANCELAR);
    if (aviso[0]) { est_cor(cr, T.perigo, 1); est_rotulo(cr, aviso, m + 18, by + 54 + 20, cw - 36, 13.5, 1, 0); }
}
static void publica(void) {
    if (!tu_estado_abre("TAREFAS_ESTADO")) return;
    FILE *f = tu_est_f;
    { int ox = 0, oy = 0; Window ch; if (d) XTranslateCoordinates(d, win, DefaultRootWindow(d), 0, 0, &ox, &oy, &ch); fprintf(f, "origem=%d %d\n", ox, oy); }   /* o WM põe a janela abaixo da barra */
    fprintf(f, "tela=%s\nW=%d\nH=%d\nlistas=%d\naberta=%s\nitens=%d\nfeitos=%d\nform=%d\nopc=%d\nfoco_novo=%d\nnovo=%s\ncampo=%s\nsel=%d\nteclado=%d\naviso=%s\nrol=%.0f\n",
            tela == T_ITENS ? "itens" : "listas", W, H, nls, aberta, nit, tela == T_ITENS ? n_feitos() : 0, form, opc, foco_novo, novo, campo,
            est_mt.aberto, teclado_vis, aviso, rol);
    if (tela == T_ITENS) for (int i = 0; i < nit; i++) fprintf(f, "item %d %d %s\n", i, it[i].feito, it[i].txt);
    else for (int i = 0; i < nls; i++) fprintf(f, "lista %d %d %d %s\n", i, ls[i].total, ls[i].feitos, ls[i].nome);
    tu_estado_fecha();
}
static void desenha(void) {
    if (!cr) return;
    if (idioma_confere() && d) est_janela_app(d, win, _("Tarefas"), "tarefas");
    cairo_push_group(cr); zonas_limpa(); tema_carrega(); est_fundo(cr, W, H);
    if (tela == T_ITENS) desenha_itens(); else desenha_listas();
    if (form) desenha_form();
    est_mt_desenha(cr, W, H);
    cairo_pop_group_to_source(cr); cairo_paint(cr); cairo_surface_flush(sup); if (d) XFlush(d);
    publica();
}

/* ---------------------------------------------------------------- toques e teclas */
static char *campo_foco(size_t *n) {
    if (form) { *n = sizeof campo; return campo; }
    if (foco_novo) { *n = sizeof novo; return novo; }
    return NULL;
}
static void toque(int z) {
    if (est_mt.aberto) { size_t n; char *c = campo_foco(&n); if (c) est_mt_toque(z, d, win, c, n); else est_mt.aberto = 0; return; }
    if (form) {
        if (z == Z_F_SALVAR) { if (confirma_form()) fecha_form(); }
        else if (z == Z_F_CANCELAR) { aviso[0] = 0; fecha_form(); }
        else if (z == Z_F_APAGAR && form == F_ITEM) { tira_item(form_alvo); grava_itens(); fecha_form(); }
        return;
    }
    if (opc >= 0) {
        int i = opc; opc = -1;
        if (z == Z_O_RENOMEAR) abre_form(F_RENOMEAR, i, ls[i].nome);
        else if (z == Z_O_APAGAR) apaga_lista(i);
        return;
    }
    if (z == Z_DESFAZ) { desfaz(); return; }
    if (z != Z_CAMPO_NOVO && z != Z_ADD) { aviso[0] = 0; aviso_desfaz = 0; }
    if (tela == T_LISTAS) {
        if (z >= Z_LISTA && z < Z_LISTA + nls) abre_lista(ls[z - Z_LISTA].nome);
        else if (z >= Z_OPC && z < Z_OPC + nls) opc = z - Z_OPC;
        else if (z == Z_NOVA_LISTA) abre_form(F_NOVA_LISTA, -1, "");
        return;
    }
    if (z >= Z_CHECK && z < Z_CHECK + nit) { alterna(z - Z_CHECK); return; }
    if (z >= Z_TEXTO && z < Z_TEXTO + nit) { abre_form(F_ITEM, z - Z_TEXTO, it[z - Z_TEXTO].txt); return; }
    switch (z) {
    case Z_VOLTAR: volta(); break;
    case Z_LIMPAR: limpa_feitos(); break;
    case Z_CAMPO_NOVO: if (!foco_novo) { foco_novo = 1; est_mt.tudo = 0; teclado(1); } break;
    case Z_ADD: if (novo[0]) acrescenta(); else { foco_novo = 1; teclado(1); } break;
    default: if (foco_novo) { foco_novo = 0; est_mt.tudo = 0; teclado(0); }
    }
}
static void tecla(XKeyEvent *k) {
    char b[16]; KeySym ks; XLookupString(k, b, sizeof b, &ks, NULL);
    size_t n; char *c = campo_foco(&n);
    if (ks == XK_Escape) {
        if (form) { aviso[0] = 0; fecha_form(); }
        else if (opc >= 0) opc = -1;
        else if (foco_novo) { foco_novo = 0; teclado(0); }
        else if (tela == T_ITENS) volta();
        else sair = 1;
        return;
    }
    if (!c) {   /* lista aberta sem foco: começar a digitar vai para o "Novo item" */
        char u[8];
        if (tela == T_ITENS && !(k->state & ControlMask) && tu_utf8_de_keysym(ks, u) > 0) { foco_novo = 1; teclado(1); c = novo; n = sizeof novo; }
        else return;
    }
    size_t l = strlen(c);
    if (est_tecla_colar(k)) est_mt_cola(d, win, c, n);
    else if (ks == XK_BackSpace) { if (!est_mt_substitui(c)) { l = tu_ant(c, (int)l); c[l] = 0; } }
    else if (ks == XK_Return || ks == XK_KP_Enter) {
        if (form) { if (confirma_form()) fecha_form(); }
        else acrescenta();   /* o campo continua aberto para o próximo item */
    } else if (!(k->state & ControlMask)) {
        char u[8]; int m = tu_utf8_de_keysym(ks, u);
        if (m > 0) { if (est_mt_substitui(c)) l = strlen(c); if (l + m < n - 1) { memcpy(c + l, u, m); c[l + m] = 0; } }
    }
}

/* ---------------------------------------------------------------- principal */
static void ao_sinal(int s) { (void)s; sair = 1; }
int main(int argc, char **argv) {
    EST_TEXTO_RESPONSIVO = 1;   /* F6 (docs/36 §18): est_texto/est_botao/est_pilula com limite → curta, piso 0,85×, "…" */
    (void)argc; (void)argv;
    const char *e = getenv("TAREFAS_DIR");
    snprintf(DIRT, sizeof DIRT, "%s", e && *e ? e : "/root/Tarefas");
    snprintf(FEITOS, sizeof FEITOS, "%s/.feitos", DIRT); snprintf(LIXO, sizeof LIXO, "%s/.lixeira", DIRT);
    tu_mkdir_p(DIRT);
    const char *png = getenv("TAREFAS_PNG");
    if (png) {
        tema_carrega(); idioma_inicia("tarefas");
        if (getenv("TAREFAS_W")) W = atoi(getenv("TAREFAS_W"));
        if (getenv("TAREFAS_H")) H = atoi(getenv("TAREFAS_H"));
        sup = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H); cr = cairo_create(sup);
        int t = getenv("TAREFAS_TELA") ? atoi(getenv("TAREFAS_TELA")) : 0;
        carrega_listas();
        if (t == 1 && nls) abre_lista(ls[0].nome);
        desenha(); cairo_surface_write_to_png(sup, png); return 0;
    }
    if (!(d = XOpenDisplay(NULL))) { fprintf(stderr, "tarefas: sem DISPLAY\n"); return 1; }
    tema_carrega();
    if (est_ja_aberto(d, "tarefas")) return 0;
    idioma_inicia("tarefas");
    struct sigaction sg; memset(&sg, 0, sizeof sg); sg.sa_handler = ao_sinal; sigaction(SIGTERM, &sg, NULL); sigaction(SIGINT, &sg, NULL); sigaction(SIGHUP, &sg, NULL);
    signal(SIGCHLD, SIG_IGN);
    scr = DefaultScreen(d); W = DisplayWidth(d, scr); H = DisplayHeight(d, scr);
    win = XCreateSimpleWindow(d, RootWindow(d, scr), 0, 0, W, H, 0, 0, BlackPixel(d, scr));
    est_janela_app(d, win, _("Tarefas"), "tarefas");
    { long pid = getpid(); XChangeProperty(d, win, XInternAtom(d, "_NET_WM_PID", False), XA_CARDINAL, 32, PropModeReplace, (unsigned char *)&pid, 1); }
    XSelectInput(d, win, ExposureMask | ButtonPressMask | ButtonReleaseMask | ButtonMotionMask | StructureNotifyMask | KeyPressMask);
    XMapRaised(d, win); est_mt_liga(d, win, desenha);
    sup = cairo_xlib_surface_create(d, win, DefaultVisual(d, scr), W, H); cr = cairo_create(sup);
    carrega_listas();
    int alvo = -1, py0 = 0, arrastou = 0; double rol0 = 0; XEvent ev; EstGesto gst = {0};
    while (!sair) {
        while (!XPending(d) && !sair) {
            fd_set fs; FD_ZERO(&fs); FD_SET(ConnectionNumber(d), &fs);
            select(ConnectionNumber(d) + 1, &fs, NULL, NULL, NULL);   /* sem prazo: nada roda parado */
        }
        if (sair) break;
        XNextEvent(d, &ev);
        if (est_pediu_fechar(&ev)) break;
        if (ev.type == Expose && ev.xexpose.count == 0) desenha();
        else if (ev.type == ConfigureNotify && (ev.xconfigure.width != W || ev.xconfigure.height != H)) {
            W = ev.xconfigure.width; H = ev.xconfigure.height; cairo_xlib_surface_set_size(sup, W, H);
            if (foco_novo) seguir_fim = 1;
            desenha();
        } else if (ev.type == KeyPress) { tecla(&ev.xkey); desenha(); }
        else if (ev.type == ButtonPress && ev.xbutton.button == 3) {   /* segurar num campo: Copiar/Colar/Selecionar tudo */
            int z = zona_em(ev.xbutton.x, ev.xbutton.y);
            if (!est_mt.aberto && (z == Z_F_CAMPO || z == Z_CAMPO_NOVO)) {
                if (z == Z_CAMPO_NOVO && !foco_novo) { foco_novo = 1; teclado(1); desenha(); }
                est_mt_abre(ev.xbutton.x, ev.xbutton.y, 0); alvo = -2; desenha();
            }
        } else if (ev.type == ButtonPress && (ev.xbutton.button == 4 || ev.xbutton.button == 5)) {
            rol += ev.xbutton.button == 4 ? -IH : IH; desenha();
        } else if (ev.type == ButtonPress && ev.xbutton.button == 1) {
            est_gesto_aperta(&gst, &ev.xbutton);   /* 23/12 (NO6): toque × rolagem */
            if (est_mt_aperta(ev.xbutton.x, ev.xbutton.y)) { alvo = -2; continue; }
            int z = zona_em(ev.xbutton.x, ev.xbutton.y);
            alvo = z; py0 = ev.xbutton.y; arrastou = 0; rol0 = rol;
            if (!form && opc < 0 && tela == T_ITENS && z >= Z_ALCA && z < Z_ALCA + nit) {   /* pega o item pela alça */
                arr = z - Z_ALCA; arr_y = ev.xbutton.y;
                arr_off = ev.xbutton.y - (topo_area + arr * IH - rol);
                desenha(); continue;
            }
            if (z != Z_LISTA_AREA) { est_realca(cr, sup, ev.xbutton.x, ev.xbutton.y); XFlush(d); }
        } else if (ev.type == MotionNotify && (alvo >= 0 || arr >= 0)) {
            while (XCheckTypedWindowEvent(d, win, MotionNotify, &ev)) ;
            est_gesto_move(&gst, ev.xmotion.x, ev.xmotion.y);
            if (arr >= 0) {
                arr_y = ev.xmotion.y;
                double fundo = H - (aviso[0] ? 58 : 0);   /* perto das bordas: rola junto */
                if (arr_y < topo_area + 20) rol -= 12; else if (arr_y > fundo - 20) rol += 12;
                desenha(); continue;
            }
            int dy = ev.xmotion.y - py0;
            int rolavel = !form && opc < 0 && (alvo == Z_LISTA_AREA || (alvo >= Z_LISTA && alvo < Z_LISTA + nls) ||
                          (alvo >= Z_CHECK && alvo < Z_CHECK + nit) || (alvo >= Z_TEXTO && alvo < Z_TEXTO + nit));
            if (rolavel && (arrastou || abs(dy) > 14)) { arrastou = 1; rol = rol0 - dy; desenha(); }
        } else if (ev.type == ButtonRelease && ev.xbutton.button == 1) {
            if (arr >= 0) {
                int alvo_i = (int)floor((arr_y - arr_off - topo_area + rol + IH / 2) / IH);
                int de = arr; arr = -1; move_item(de, alvo_i); alvo = -1; desenha(); continue;
            }
            if (alvo == -2) { alvo = -1; desenha(); continue; }
            int z = zona_em(ev.xbutton.x, ev.xbutton.y);
            int gclique = est_gesto_clique(&gst, &ev.xbutton);
            if (!arrastou && alvo != -1) {
                if (est_mt.aberto) toque(z);
                else if (alvo >= Z_LISTA && alvo < Z_ALCA ? gclique : z == alvo) toque(alvo);   /* 23/12 (NO6): item só com toque curto e parado */
            }
            alvo = -1; arrastou = 0; desenha();
        }
    }
    if (teclado_vis) est_executa("teclado esconder");
    XDestroyWindow(d, win); XCloseDisplay(d);
    return 0;
}
