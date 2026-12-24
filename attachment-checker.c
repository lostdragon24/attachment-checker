#include <gtk/gtk.h>
#include <glib/gi18n.h>
#include <gmodule.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#include <evolution/e-util/e-util.h>
#include <evolution/mail/em-config.h>
#include <evolution/mail/em-event.h>
#include <evolution/composer/e-msg-composer.h>

#include "attachment-checker.h"

// Пути к конфигурационным файлам
#define SYSTEM_CONFIG_FILE "/etc/evolution-attachment-checker/words.conf"
#define USER_CONFIG_FILE ".config/evolution-attachment-checker/words.conf"

// Ключи директив в текстовом конфигурационном файле
#define KEY_CHECK_ATTACHMENTS "check-attachments"
#define KEY_CHECK_MESSAGE_BODY "check-message-body"
#define KEY_CASE_SENSITIVE "case-sensitive"

// Получение пути к пользовательскому конфигу
static gchar *
get_user_config_path(void)
{
    return g_build_filename(g_get_home_dir(), USER_CONFIG_FILE, NULL);
}

// Разбор булева значения из текстового конфига
static gboolean
parse_bool_value(const gchar *value, gboolean *out)
{
    if (!value || !out)
        return FALSE;

    if (!g_ascii_strcasecmp(value, "true") ||
        !g_ascii_strcasecmp(value, "yes") ||
        !g_ascii_strcasecmp(value, "on") ||
        strcmp(value, "1") == 0) {
        *out = TRUE;
        return TRUE;
    }

    if (!g_ascii_strcasecmp(value, "false") ||
        !g_ascii_strcasecmp(value, "no") ||
        !g_ascii_strcasecmp(value, "off") ||
        strcmp(value, "0") == 0) {
        *out = FALSE;
        return TRUE;
    }

    return FALSE;
}

static void
add_default_words(GPtrArray *words_array)
{
    g_ptr_array_add(words_array, g_strdup("confidential"));
    g_ptr_array_add(words_array, g_strdup("secret"));
    g_ptr_array_add(words_array, g_strdup("password"));
    g_ptr_array_add(words_array, g_strdup("private"));
    g_ptr_array_add(words_array, g_strdup("internal"));
    g_ptr_array_add(words_array, g_strdup("draft"));
}

// Загрузка конфигурации из одного файла.
// Возвращает TRUE, если файл удалось открыть.
static gboolean
load_config_from_file(const gchar *path, AttachmentCheckerConfig *config)
{
    FILE *file;
    GPtrArray *words_array;
    char line[1024];

    g_return_val_if_fail(config != NULL, FALSE);

    file = fopen(path, "r");
    if (!file)
        return FALSE;

    words_array = g_ptr_array_new_with_free_func(g_free);

    while (fgets(line, sizeof(line), file)) {
        gchar *stripped = g_strstrip(g_strdup(line));

        // Пропускаем пустые строки и комментарии
        if (stripped[0] == '\0' || stripped[0] == '#') {
            g_free(stripped);
            continue;
        }

        // Директивы настроек имеют вид @ключ=значение
        if (stripped[0] == '@') {
            gchar *equals = strchr(stripped + 1, '=');
            if (equals) {
                gchar *key;
                gchar *value;
                gboolean bool_value;

                *equals = '\0';
                key = g_strstrip(stripped + 1);
                value = g_strstrip(equals + 1);

                if (parse_bool_value(value, &bool_value)) {
                    if (g_ascii_strcasecmp(key, KEY_CHECK_ATTACHMENTS) == 0)
                        config->check_attachments = bool_value;
                    else if (g_ascii_strcasecmp(key, KEY_CHECK_MESSAGE_BODY) == 0)
                        config->check_message_body = bool_value;
                    else if (g_ascii_strcasecmp(key, KEY_CASE_SENSITIVE) == 0)
                        config->case_sensitive = bool_value;
                }
            }
            g_free(stripped);
            continue;
        }

        g_ptr_array_add(words_array, stripped);
    }

    fclose(file);

    g_ptr_array_add(words_array, NULL);
    g_strfreev(config->forbidden_words);
    config->forbidden_words = (gchar **)g_ptr_array_free(words_array, FALSE);

    return TRUE;
}

// Загрузка настроек: пользовательский файл, затем системный, затем значения по умолчанию
AttachmentCheckerConfig *
attachment_checker_config_load(void)
{
    AttachmentCheckerConfig *config;
    gchar *user_path;
    gboolean loaded;

    config = g_new0(AttachmentCheckerConfig, 1);
    config->check_attachments = TRUE;
    config->check_message_body = TRUE;
    config->case_sensitive = FALSE;

    user_path = get_user_config_path();
    loaded = load_config_from_file(user_path, config);
    if (!loaded)
        loaded = load_config_from_file(SYSTEM_CONFIG_FILE, config);
    g_free(user_path);

    if (!loaded) {
        GPtrArray *words_array = g_ptr_array_new_with_free_func(g_free);
        add_default_words(words_array);
        g_ptr_array_add(words_array, NULL);
        config->forbidden_words = (gchar **)g_ptr_array_free(words_array, FALSE);
    }

    return config;
}

void
attachment_checker_config_free(AttachmentCheckerConfig *config)
{
    if (!config)
        return;

    g_strfreev(config->forbidden_words);
    g_free(config);
}

// Сохранение настроек в пользовательский текстовый файл
gboolean
attachment_checker_config_save(const AttachmentCheckerConfig *config)
{
    gchar *path;
    gchar *dir;
    FILE *file;
    time_t now;
    struct tm tm_now;
    gchar date_buf[64];

    if (!config)
        return FALSE;

    path = get_user_config_path();
    dir = g_path_get_dirname(path);
    g_mkdir_with_parents(dir, 0755);
    g_free(dir);

    file = fopen(path, "w");
    if (!file) {
        g_warning("Failed to save configuration to %s", path);
        g_free(path);
        return FALSE;
    }
    g_free(path);

    now = time(NULL);
    date_buf[0] = '\0';
    if (localtime_r(&now, &tm_now))
        strftime(date_buf, sizeof(date_buf), "%Y-%m-%d %H:%M:%S", &tm_now);

    fprintf(file, "# Запрещённые слова для плагина Evolution Attachment Checker\n");
    fprintf(file, "# Одно слово на строку. Строки, начинающиеся с #, — комментарии.\n");
    fprintf(file, "# Настройки задаются строками вида @ключ=true|false\n");
    fprintf(file, "# Обновлено: %s\n", date_buf);
    fprintf(file, "\n");
    fprintf(file, "@%s=%s\n", KEY_CHECK_ATTACHMENTS,
            config->check_attachments ? "true" : "false");
    fprintf(file, "@%s=%s\n", KEY_CHECK_MESSAGE_BODY,
            config->check_message_body ? "true" : "false");
    fprintf(file, "@%s=%s\n", KEY_CASE_SENSITIVE,
            config->case_sensitive ? "true" : "false");
    fprintf(file, "\n");

    if (config->forbidden_words) {
        for (gint i = 0; config->forbidden_words[i]; i++) {
            const gchar *word = config->forbidden_words[i];
            if (word && *word)
                fprintf(file, "%s\n", word);
        }
    }

    fclose(file);
    return TRUE;
}

// Проверка текста на запрещённые слова
gboolean
check_text_for_forbidden_words(const gchar *text, gchar **forbidden_words,
                               gboolean case_sensitive, gchar **found_word)
{
    gchar *text_to_search;
    gchar **words_to_search;
    gboolean found = FALSE;
    gint i;

    if (!text || !forbidden_words || !forbidden_words[0])
        return FALSE;

    // Подготовка текста и слов для поиска
    if (!case_sensitive) {
        text_to_search = g_utf8_strdown(text, -1);
        words_to_search = g_new0(gchar *, g_strv_length(forbidden_words) + 1);
        for (i = 0; forbidden_words[i]; i++)
            words_to_search[i] = g_utf8_strdown(forbidden_words[i], -1);
    } else {
        text_to_search = g_strdup(text);
        words_to_search = g_strdupv(forbidden_words);
    }

    if (!text_to_search || !words_to_search) {
        g_free(text_to_search);
        g_strfreev(words_to_search);
        return FALSE;
    }

    // Поиск
    for (i = 0; words_to_search[i] && !found; i++) {
        if (words_to_search[i][0] != '\0' &&
            strstr(text_to_search, words_to_search[i])) {
            found = TRUE;
            if (found_word)
                *found_word = g_strdup(forbidden_words[i]);
        }
    }

    g_free(text_to_search);
    g_strfreev(words_to_search);

    return found;
}

// Проверка имён вложений
gboolean
check_attachment_names(EAttachmentStore *store, gchar **forbidden_words,
                       gboolean case_sensitive, gchar **found_name)
{
    GList *attachments;
    gboolean found = FALSE;

    if (!store || !forbidden_words || !forbidden_words[0])
        return FALSE;

    attachments = e_attachment_store_get_attachments(store);

    for (GList *item = attachments; item != NULL && !found; item = item->next) {
        EAttachment *attachment = E_ATTACHMENT(item->data);
        GFile *file = e_attachment_ref_file(attachment);

        if (file) {
            gchar *basename = g_file_get_basename(file);
            if (basename) {
                found = check_text_for_forbidden_words(basename, forbidden_words,
                                                       case_sensitive, found_name);
                g_free(basename);
            }
            g_object_unref(file);
        }
    }

    g_list_free_full(attachments, g_object_unref);
    return found;
}

// Получение текста письма
static gchar *
get_message_text(EMsgComposer *composer)
{
    GByteArray *raw_text;
    gchar *text = NULL;

    if (!composer)
        return NULL;

    raw_text = e_msg_composer_get_raw_message_text(composer);
    if (!raw_text)
        return NULL;

    if (raw_text->len > 0)
        text = g_strndup((const gchar *)raw_text->data, raw_text->len);

    g_byte_array_free(raw_text, TRUE);
    return text;
}

// Основная функция плагина
G_MODULE_EXPORT void
org_gnome_evolution_attachment_checker(EPlugin *ep, gpointer t)
{
    EMEventTargetComposer *target = (EMEventTargetComposer *)t;
    AttachmentCheckerConfig *config;
    gchar *found_item = NULL;
    gboolean should_cancel = FALSE;

    // Проверка валидности target
    if (!target || !target->composer) {
        g_warning("Invalid target in attachment checker");
        return;
    }

    config = attachment_checker_config_load();
    if (!config) {
        g_warning("Failed to load attachment checker configuration");
        return;
    }

    if (!config->forbidden_words || !config->forbidden_words[0]) {
        attachment_checker_config_free(config);
        return;
    }

    // Проверяем вложения если включено
    if (config->check_attachments) {
        EAttachmentView *view = e_msg_composer_get_attachment_view(target->composer);
        if (view) {
            EAttachmentStore *store = e_attachment_view_get_store(view);
            if (store && e_attachment_store_get_num_attachments(store) > 0) {
                if (check_attachment_names(store, config->forbidden_words,
                                           config->case_sensitive, &found_item)) {
                    should_cancel = TRUE;
                }
            }
        }
    }

    // Проверяем текст письма если включено и ещё не нашли нарушений
    if (!should_cancel && config->check_message_body) {
        gchar *message_text = get_message_text(target->composer);
        if (message_text && *message_text) {
            if (check_text_for_forbidden_words(message_text, config->forbidden_words,
                                               config->case_sensitive, &found_item)) {
                should_cancel = TRUE;
            }
        }
        g_free(message_text);
    }

    // Если найдены нарушения, показываем предупреждение
    if (should_cancel && found_item) {
        GtkWidget *dialog;
        gint response;
        gchar *message;

        message = g_strdup_printf(
            "Обнаружено запрещённое слово: '%s'\n\n"
            "Вы уверены, что хотите отправить это письмо?",
            found_item
        );

        dialog = gtk_message_dialog_new(
            GTK_WINDOW(target->composer),
            GTK_DIALOG_MODAL,
            GTK_MESSAGE_WARNING,
            GTK_BUTTONS_YES_NO,
            "%s", message
        );
        gtk_window_set_title(GTK_WINDOW(dialog), "Проверка безопасности");

        response = gtk_dialog_run(GTK_DIALOG(dialog));
        gtk_widget_destroy(dialog);
        g_free(message);

        // Если пользователь нажал "Нет" - отменяем отправку
        if (response != GTK_RESPONSE_YES) {
            g_object_set_data(
                G_OBJECT(target->composer),
                "presend_check_status",
                GINT_TO_POINTER(1)
            );
        }

        g_free(found_item);
    }

    attachment_checker_config_free(config);
    (void)ep;
}

// Сохранение изменений из UI в текстовый файл
static void
commit_changes(UIData *ui)
{
    GtkTreeModel *model;
    GtkTreeIter iter;
    gboolean valid;
    GPtrArray *words_array;
    gchar **words;
    AttachmentCheckerConfig config;

    if (!ui || !ui->store)
        return;

    model = GTK_TREE_MODEL(ui->store);
    words_array = g_ptr_array_new_with_free_func(g_free);

    valid = gtk_tree_model_get_iter_first(model, &iter);
    while (valid) {
        gchar *keyword = NULL;
        gtk_tree_model_get(model, &iter, WORD_KEYWORD_COLUMN, &keyword, -1);

        if (keyword) {
            gchar *trimmed = g_strstrip(g_strdup(keyword));
            if (*trimmed != '\0')
                g_ptr_array_add(words_array, trimmed);
            else
                g_free(trimmed);
            g_free(keyword);
        }

        valid = gtk_tree_model_iter_next(model, &iter);
    }

    g_ptr_array_add(words_array, NULL);
    words = (gchar **)g_ptr_array_free(words_array, FALSE);

    memset(&config, 0, sizeof(config));
    config.forbidden_words = words;
    config.check_attachments = gtk_toggle_button_get_active(
        GTK_TOGGLE_BUTTON(ui->check_attachments));
    config.check_message_body = gtk_toggle_button_get_active(
        GTK_TOGGLE_BUTTON(ui->check_message_body));
    config.case_sensitive = gtk_toggle_button_get_active(
        GTK_TOGGLE_BUTTON(ui->check_case_sensitive));

    attachment_checker_config_save(&config);
    g_strfreev(words);
}

static void
cell_edited_cb(GtkCellRendererText *cell, gchar *path_string,
               gchar *new_text, UIData *ui)
{
    GtkTreeModel *model = GTK_TREE_MODEL(ui->store);
    GtkTreeIter iter;

    if (gtk_tree_model_get_iter_from_string(model, &iter, path_string)) {
        gchar *trimmed = new_text ? g_strstrip(g_strdup(new_text)) : NULL;

        if (!trimmed || *trimmed == '\0')
            gtk_list_store_remove(ui->store, &iter);
        else
            gtk_list_store_set(ui->store, &iter,
                               WORD_KEYWORD_COLUMN, trimmed, -1);

        g_free(trimmed);
        commit_changes(ui);
    }

    (void)cell;
}

static void
word_add_clicked(GtkButton *button, UIData *ui)
{
    GtkTreeIter iter;

    gtk_list_store_append(ui->store, &iter);
    gtk_list_store_set(ui->store, &iter, WORD_KEYWORD_COLUMN, "", -1);

    GtkTreePath *path = gtk_tree_model_get_path(GTK_TREE_MODEL(ui->store), &iter);
    if (path) {
        GtkTreeViewColumn *column = gtk_tree_view_get_column(
            GTK_TREE_VIEW(ui->treeview), WORD_KEYWORD_COLUMN);
        if (column) {
            gtk_tree_view_set_cursor(GTK_TREE_VIEW(ui->treeview),
                                     path, column, TRUE);
        }
        gtk_tree_path_free(path);
    }

    (void)button;
}

static void
word_remove_clicked(GtkButton *button, UIData *ui)
{
    GtkTreeSelection *selection;
    GtkTreeModel *model;
    GtkTreeIter iter;

    selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(ui->treeview));
    if (gtk_tree_selection_get_selected(selection, &model, &iter)) {
        gtk_list_store_remove(ui->store, &iter);
        commit_changes(ui);
    }

    (void)button;
}

static void
selection_changed(GtkTreeSelection *selection, UIData *ui)
{
    GtkTreeModel *model;
    GtkTreeIter iter;

    gboolean has_selection = gtk_tree_selection_get_selected(selection, &model, &iter);
    gtk_widget_set_sensitive(ui->word_remove, has_selection);
}

static void
setting_toggled(GtkToggleButton *button, UIData *ui)
{
    commit_changes(ui);
    (void)button;
}

static void
destroy_ui_data(gpointer data)
{
    UIData *ui = (UIData *)data;

    if (!ui)
        return;

    if (ui->store)
        g_object_unref(ui->store);
    g_free(ui);
}

// Создание виджета настроек. Если parent != NULL, виджет добавляется в него.
static GtkWidget *
create_prefs_widget(GtkWidget *parent)
{
    AttachmentCheckerConfig *config;
    UIData *ui;
    GtkWidget *main_box;
    GtkWidget *check_frame;
    GtkWidget *check_box;
    GtkWidget *words_frame;
    GtkWidget *words_box;
    GtkWidget *label;
    GtkWidget *hbox;
    GtkWidget *scrolled;
    GtkWidget *vbutton_box;
    GtkCellRenderer *renderer;
    GtkTreeSelection *selection;

    config = attachment_checker_config_load();
    ui = g_new0(UIData, 1);

    // Создаём основной контейнер
    main_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_container_set_border_width(GTK_CONTAINER(main_box), 12);

    // Настройки проверок
    check_frame = gtk_frame_new(_("Что проверять"));
    check_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(check_box), 6);
    gtk_container_add(GTK_CONTAINER(check_frame), check_box);
    gtk_box_pack_start(GTK_BOX(main_box), check_frame, FALSE, FALSE, 0);

    ui->check_attachments = gtk_check_button_new_with_label(
        _("Проверять имена вложений"));
    ui->check_message_body = gtk_check_button_new_with_label(
        _("Проверять текст письма"));
    ui->check_case_sensitive = gtk_check_button_new_with_label(
        _("Учитывать регистр"));

    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(ui->check_attachments),
                                 config ? config->check_attachments : TRUE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(ui->check_message_body),
                                 config ? config->check_message_body : TRUE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(ui->check_case_sensitive),
                                 config ? config->case_sensitive : FALSE);

    gtk_box_pack_start(GTK_BOX(check_box), ui->check_attachments, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(check_box), ui->check_message_body, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(check_box), ui->check_case_sensitive, FALSE, FALSE, 0);

    // Список запрещённых слов
    words_frame = gtk_frame_new(_("Запрещённые слова"));
    words_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_container_set_border_width(GTK_CONTAINER(words_box), 6);
    gtk_container_add(GTK_CONTAINER(words_frame), words_box);
    gtk_box_pack_start(GTK_BOX(main_box), words_frame, TRUE, TRUE, 0);

    // Пояснение
    label = gtk_label_new(
        _("Слова, которые не должны присутствовать в письме или именах вложений:"));
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_box_pack_start(GTK_BOX(words_box), label, FALSE, FALSE, 0);

    // Контейнер для списка и кнопок
    hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    gtk_box_pack_start(GTK_BOX(words_box), hbox, TRUE, TRUE, 0);

    // Scrolled window со списком
    scrolled = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled),
                                   GTK_POLICY_AUTOMATIC,
                                   GTK_POLICY_AUTOMATIC);
    gtk_widget_set_size_request(scrolled, 300, 200);
    gtk_box_pack_start(GTK_BOX(hbox), scrolled, TRUE, TRUE, 0);

    ui->treeview = gtk_tree_view_new();
    gtk_container_add(GTK_CONTAINER(scrolled), ui->treeview);

    // Кнопки управления списком
    vbutton_box = gtk_button_box_new(GTK_ORIENTATION_VERTICAL);
    gtk_button_box_set_layout(GTK_BUTTON_BOX(vbutton_box), GTK_BUTTONBOX_START);
    gtk_box_set_spacing(GTK_BOX(vbutton_box), 6);
    gtk_box_pack_start(GTK_BOX(hbox), vbutton_box, FALSE, FALSE, 0);

    ui->word_add = gtk_button_new_with_label(_("Добавить"));
    ui->word_remove = gtk_button_new_with_label(_("Удалить"));
    gtk_container_add(GTK_CONTAINER(vbutton_box), ui->word_add);
    gtk_container_add(GTK_CONTAINER(vbutton_box), ui->word_remove);

    // Создаём модель для списка
    ui->store = gtk_list_store_new(WORD_N_COLUMNS, G_TYPE_STRING);
    gtk_tree_view_set_model(GTK_TREE_VIEW(ui->treeview), GTK_TREE_MODEL(ui->store));

    // Колонка со словами
    renderer = gtk_cell_renderer_text_new();
    gtk_tree_view_insert_column_with_attributes(
        GTK_TREE_VIEW(ui->treeview), -1, _("Слова"),
        renderer, "text", WORD_KEYWORD_COLUMN, NULL);
    g_object_set(renderer, "editable", TRUE, NULL);
    g_signal_connect(renderer, "edited", G_CALLBACK(cell_edited_cb), ui);

    // Выделение
    selection = gtk_tree_view_get_selection(GTK_TREE_VIEW(ui->treeview));
    gtk_tree_selection_set_mode(selection, GTK_SELECTION_SINGLE);
    g_signal_connect(selection, "changed", G_CALLBACK(selection_changed), ui);

    // Сигналы кнопок и переключателей
    g_signal_connect(ui->word_add, "clicked", G_CALLBACK(word_add_clicked), ui);
    g_signal_connect(ui->word_remove, "clicked", G_CALLBACK(word_remove_clicked), ui);
    g_signal_connect(ui->check_attachments, "toggled",
                     G_CALLBACK(setting_toggled), ui);
    g_signal_connect(ui->check_message_body, "toggled",
                     G_CALLBACK(setting_toggled), ui);
    g_signal_connect(ui->check_case_sensitive, "toggled",
                     G_CALLBACK(setting_toggled), ui);

    // Загружаем существующие слова
    if (config && config->forbidden_words) {
        for (gint i = 0; config->forbidden_words[i]; i++) {
            if (!config->forbidden_words[i][0])
                continue;
            GtkTreeIter iter;
            gtk_list_store_append(ui->store, &iter);
            gtk_list_store_set(ui->store, &iter,
                               WORD_KEYWORD_COLUMN, config->forbidden_words[i], -1);
        }
    }
    attachment_checker_config_free(config);

    gtk_widget_set_sensitive(ui->word_remove, FALSE);

    g_object_set_data_full(G_OBJECT(main_box), "ui-data", ui, destroy_ui_data);

    if (parent)
        gtk_box_pack_start(GTK_BOX(parent), main_box, TRUE, TRUE, 0);

    gtk_widget_show_all(main_box);
    return main_box;
}

// Фабрика элемента настроек Evolution (EConfigHookItemFactoryFunc)
G_MODULE_EXPORT GtkWidget *
attachment_checker_prefs_factory(EPlugin *plugin, EConfigHookItemFactoryData *data)
{
    (void)plugin;

    if (!data)
        return NULL;

    return create_prefs_widget(data->parent);
}

// Старый API plugin-lib (оставлен для совместимости)
G_MODULE_EXPORT GtkWidget *
e_plugin_lib_get_configure_widget(EPlugin *plugin)
{
    (void)plugin;
    return create_prefs_widget(NULL);
}

// Функция инициализации плагина
G_MODULE_EXPORT gint
e_plugin_lib_enable(EPlugin *ep, gint enable)
{
    (void)ep;
    (void)enable;
    return 0;
}
