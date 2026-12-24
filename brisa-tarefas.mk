################################################################################
# brisa-tarefas — Brisa Tarefas (C2, docs/28): listas de tarefas/compras no formato todo.txt (/root/Tarefas).
# 0.1 21/12/2026. tarefas-teste: teste automático no tablet (uinput/XTest; relatório /tmp/tarefas-teste.txt). App da loja.
################################################################################
BRISA_TAREFAS_VERSION = 0.1
BRISA_TAREFAS_SITE = $(BR2_EXTERNAL_AINOL_PATH)/package/brisa-tarefas/src
BRISA_TAREFAS_SITE_METHOD = local
BRISA_TAREFAS_LICENSE = GPL-3.0+
BRISA_TAREFAS_DEPENDENCIES = xlib_libX11 xlib_libXtst xlib_libXi cairo host-pkgconf
define BRISA_TAREFAS_BUILD_CMDS
	$(TARGET_CC) $(TARGET_CFLAGS) -std=gnu99 -O2 -Wall -Wno-format-truncation -I$(BR2_EXTERNAL_AINOL_PATH)/package/comum -o $(@D)/tarefas $(@D)/tarefas.c \
		$$($(PKG_CONFIG_HOST_BINARY) --cflags --libs cairo cairo-xlib x11) -lm $(TARGET_LDFLAGS)
	$(TARGET_CC) $(TARGET_CFLAGS) -std=gnu99 -O2 -Wall -Wno-format-truncation -I$(BR2_EXTERNAL_AINOL_PATH)/package/comum -o $(@D)/tarefas-teste $(@D)/tarefas-teste.c \
		$$($(PKG_CONFIG_HOST_BINARY) --cflags --libs cairo x11 xtst xi) -lm $(TARGET_LDFLAGS)
endef
define BRISA_TAREFAS_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/tarefas $(TARGET_DIR)/usr/bin/tarefas
	$(INSTALL) -D -m 0755 $(@D)/tarefas-teste $(TARGET_DIR)/usr/bin/tarefas-teste
	for f in $(BR2_EXTERNAL_AINOL_PATH)/package/brisa-tarefas/idiomas/*.txt; do \
		$(INSTALL) -D -m 0644 $$f $(TARGET_DIR)/usr/share/estacao/idiomas/$$(basename $$f .txt)/tarefas.txt || exit 1; \
	done
endef
$(eval $(generic-package))
