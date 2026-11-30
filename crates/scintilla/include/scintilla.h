/* SPDX-FileCopyrightText: 2026 Kogical
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 * C ABI for the `scintilla` connected-device discovery and battery crate.
 */
#ifndef SCINTILLA_H
#define SCINTILLA_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct ScintillaClient ScintillaClient;

/**
 * Creates a new scintilla client with its own internal Tokio runtime.
 * When deduplicate_by_accuracy is true, cross-transport duplicates (e.g. Bluetooth + KDE Connect)
 * are merged by picking the more accurate battery source; when false, both entries are returned.
 * Returns NULL if initialization fails.
 */
ScintillaClient *scintilla_client_new(
    bool include_stubs,
    bool enable_vendor_probing,
    bool deduplicate_by_accuracy
);

/**
 * Frees a client created by scintilla_client_new. Passing NULL is a no-op.
 */
void scintilla_client_free(ScintillaClient *client);

/**
 * Performs a oneshot discovery and returns a UTF-8 JSON array of devices.
 * The returned string must be freed with scintilla_string_free().
 * Returns NULL on error.
 */
char *scintilla_client_discover_json(ScintillaClient *client);

/**
 * Frees a string returned by scintilla_client_discover_json() or
 * scintilla_udev_install_command(). Passing NULL is a no-op.
 */
void scintilla_string_free(char *ptr);

/**
 * Cancels a discovery running on another thread (it then returns NULL promptly) and every
 * later one. Thread-safe; meant for shutdown, before scintilla_client_free(). NULL is a no-op.
 */
void scintilla_client_cancel(const ScintillaClient *client);

/**
 * Forgets cached vendor readings so the next discovery asks every device again.
 */
void scintilla_client_clear_cache(const ScintillaClient *client);

/**
 * Returns a one-line shell command (bash, zsh, fish) that merges the full bundled udev ruleset
 * into /etc/udev/rules.d/71-scintilla-local.rules and reloads udev.
 * Free with scintilla_string_free(). Returns NULL on error.
 */
char *scintilla_udev_install_command(void);

/**
 * Installs udev rules via Polkit (pkexec), triggering the native admin modal.
 * Rules are merged into /etc/udev/rules.d/71-scintilla-local.rules (never overwritten).
 * Pass NULL for rules_content to install the full bundled ruleset.
 * Returns true on success.
 */
bool scintilla_apply_udev_rules(ScintillaClient *client, const char *rules_content);

#ifdef __cplusplus
}
#endif

#endif /* SCINTILLA_H */
