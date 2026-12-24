#ifndef ATTACHMENT_CHECKER_H
#define ATTACHMENT_CHECKER_H

#include <gtk/gtk.h>
#include <glib/gi18n.h>
#include <gio/gio.h>

typedef struct _EAttachmentStore EAttachmentStore;

// Структура настроек плагина (хранятся в текстовом файле)
typedef struct {
    gchar **forbidden_words;
    gboolean check_attachments;
    gboolean check_message_body;
    gboolean case_sensitive;
} AttachmentCheckerConfig;

// Структура для UI настроек
typedef struct {
    GtkWidget *treeview;
    GtkWidget *word_add;
    GtkWidget *word_remove;
    GtkListStore *store;
    GtkWidget *check_attachments;
    GtkWidget *check_message_body;
    GtkWidget *check_case_sensitive;
} UIData;

// Колонки для TreeView
enum {
    WORD_KEYWORD_COLUMN,
    WORD_N_COLUMNS
};

// Конфигурация
AttachmentCheckerConfig *attachment_checker_config_load(void);
void attachment_checker_config_free(AttachmentCheckerConfig *config);
gboolean attachment_checker_config_save(const AttachmentCheckerConfig *config);

// Проверки
gboolean check_text_for_forbidden_words(const gchar *text, gchar **forbidden_words,
                                         gboolean case_sensitive, gchar **found_word);
gboolean check_attachment_names(EAttachmentStore *store, gchar **forbidden_words,
                                  gboolean case_sensitive, gchar **found_name);

#endif /* ATTACHMENT_CHECKER_H */
