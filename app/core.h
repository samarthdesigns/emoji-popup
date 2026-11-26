// C interface of the shared Rust core (emoji-app/core). Every char* result is JSON; free with ec_free.
#pragma once
extern "C" {
char *ec_settings_get();
char *ec_settings_set(const char *json);
char *ec_test();
char *ec_suggest(const char *context, const char *vibe, bool force_local);
bool ec_ready();
char *ec_top();
void ec_record(const char *emoji);
void ec_free(char *);
}
