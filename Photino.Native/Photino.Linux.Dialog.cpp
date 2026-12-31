#ifdef __linux__
#include "Photino.Dialog.h"

enum DialogType {
    OpenFile,
    OpenFolder,
    SaveFile
};

void AddFilters(GtkWidget* dialog, AutoString* filters, int filterCount)
{
    for (int i = 0; i < filterCount; i++) {
        if (!filters[i]) continue;
        gchar **parts = g_strsplit(filters[i], "|", 2);
        if (!parts[0] || !*parts[0] || !parts[1] || !*parts[1]) {
            g_strfreev(parts);
            continue;
        }

        GtkFileFilter *filter = gtk_file_filter_new();
        gtk_file_filter_set_name(filter, parts[0]);
        gchar **patterns = g_strsplit(parts[1], ";", -1);
        for (gchar **pattern = patterns; *pattern; ++pattern)
            if (**pattern) gtk_file_filter_add_pattern(filter, *pattern);
        g_strfreev(patterns);
        g_strfreev(parts);
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), filter);
    }
}

AutoString* ShowDialog(DialogType type, AutoString title, AutoString defaultPath, bool multiSelect, AutoString* filters, int filterCount, int* resultCount, AutoString defaultFileName = NULL) {
    GtkFileChooserAction action;
    const char* buttonText;
    switch (type) {
        case OpenFile:
            action = GTK_FILE_CHOOSER_ACTION_OPEN;
            buttonText = "_Open";
            break;
        case OpenFolder:
            action = GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER;
            buttonText = "_Select";
            break;
        case SaveFile:
            action = GTK_FILE_CHOOSER_ACTION_SAVE;
            buttonText = "_Save";
            break;
        default:
            return nullptr;
    }

    GtkWidget* dialog = gtk_file_chooser_dialog_new(
        title, NULL, action,
        "_Cancel", GTK_RESPONSE_CANCEL, 
        buttonText, GTK_RESPONSE_ACCEPT,
        NULL);

    if (defaultPath != NULL) {
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(dialog), defaultPath);
    }
    if (type == OpenFile || type == OpenFolder) {
        gtk_file_chooser_set_select_multiple(GTK_FILE_CHOOSER(dialog), multiSelect);
    }
    if (type == SaveFile) {
        gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
        gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), defaultFileName);
    }
    if (type == OpenFile || type == SaveFile) {
        AddFilters(dialog, filters, filterCount);
    }

    gint res = gtk_dialog_run(GTK_DIALOG(dialog));

    if (res != GTK_RESPONSE_ACCEPT) {
        if (type == OpenFile || type == OpenFolder)
            *resultCount = 0;

        gtk_widget_destroy(dialog);
        return NULL;
    }

    if (type == OpenFile || type == OpenFolder) {
        GSList* pathList = gtk_file_chooser_get_filenames(GTK_FILE_CHOOSER(dialog));
        int count = g_slist_length(pathList);
        char** results = new char*[count];
        int i = 0;
        for (GSList* node = pathList; node; node = node->next) {
            results[i++] = static_cast<char*>(node->data);
        }
        g_slist_free(pathList);
        *resultCount = count;
        gtk_widget_destroy(dialog);
        return results;
    }
    else {
        char* result = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        gtk_widget_destroy(dialog);
        return new char*[1] { result };
    }
}

PhotinoDialog::PhotinoDialog() {}

PhotinoDialog::~PhotinoDialog() {}

AutoString* PhotinoDialog::ShowOpenFile(AutoString title, AutoString defaultPath, bool multiSelect, AutoString* filters, int filterCount, int* resultCount)
{
    return ShowDialog(OpenFile, title, defaultPath, multiSelect, filters, filterCount, resultCount);
}

AutoString* PhotinoDialog::ShowOpenFolder(AutoString title, AutoString defaultPath, bool multiSelect, int* resultCount)
{
    return ShowDialog(OpenFolder, title, defaultPath, multiSelect, NULL, 0, resultCount);
}

AutoString PhotinoDialog::ShowSaveFile(AutoString title, AutoString defaultPath, AutoString* filters, int filterCount, AutoString defaultFileName)
{
    char** result = ShowDialog(SaveFile, title, defaultPath, false, filters, filterCount, NULL, defaultFileName);
    if (!result) return nullptr;
    char* path = result[0];
    delete[] result;
    return path;
}

DialogResult PhotinoDialog::ShowMessage(AutoString title, AutoString text, DialogButtons buttons, DialogIcon icon)
{
    GtkWidget* dialog;
    GtkMessageType type;

    switch (icon) {
        case DialogIcon::Info:
            type = GTK_MESSAGE_INFO;
            break;
        case DialogIcon::Warning:
            type = GTK_MESSAGE_WARNING;
            break;
        case DialogIcon::Error:
            type = GTK_MESSAGE_ERROR;
            break;
        case DialogIcon::Question:
            type = GTK_MESSAGE_QUESTION;
            break;
        default:
            type = GTK_MESSAGE_OTHER;
            break;
    }

    dialog = gtk_message_dialog_new(nullptr,
                                    GTK_DIALOG_MODAL,
                                    type,
                                    GTK_BUTTONS_NONE,
                                    "%s",
                                    title);
    gtk_message_dialog_set_markup(GTK_MESSAGE_DIALOG(dialog), text);

    switch (buttons) {
        case DialogButtons::Ok:
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Ok", (gint)DialogResult::Ok);
            break;
        case DialogButtons::OkCancel:
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Ok", (gint)DialogResult::Ok);
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Cancel", (gint)DialogResult::Cancel);
            break;
        case DialogButtons::YesNo:
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Yes", (gint)DialogResult::Yes);
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_No", (gint)DialogResult::No);
            break;
        case DialogButtons::YesNoCancel:
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Yes", (gint)DialogResult::Yes);
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_No", (gint)DialogResult::No);
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Cancel", (gint)DialogResult::Cancel);
            break;
        case DialogButtons::RetryCancel:
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Retry", (gint)DialogResult::Retry);
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Cancel", (gint)DialogResult::Cancel);
            break;
        case DialogButtons::AbortRetryIgnore:
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Abort", (gint)DialogResult::Abort);
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Retry", (gint)DialogResult::Retry);
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Ignore", (gint)DialogResult::Ignore);
            break;
        default:
            gtk_dialog_add_button(GTK_DIALOG(dialog), "_Ok", (gint)DialogResult::Ok);
            break;
    }

    gint result = gtk_dialog_run(GTK_DIALOG(dialog));
    gtk_widget_destroy(dialog);

    switch (result) {
        case GTK_RESPONSE_CLOSE:
            return DialogResult::Cancel;
        case (gint)DialogResult::Ok:
            return DialogResult::Ok;
        case (gint)DialogResult::Yes:
            return DialogResult::Yes;
        case (gint)DialogResult::No:
            return DialogResult::No;
        case (gint)DialogResult::Cancel:
            return DialogResult::Cancel;
        case (gint)DialogResult::Abort:
            return DialogResult::Abort;
        case (gint)DialogResult::Retry:
            return DialogResult::Retry;
        case (gint)DialogResult::Ignore:
            return DialogResult::Ignore;
        default:
            return DialogResult::Cancel;
    }
}
#endif