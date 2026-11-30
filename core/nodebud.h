/* Node Budding C API.
 *
 * Every call takes and returns JSON text, so any language that can call C can drive the
 * engine. Strings returned as char* are owned by the caller: release them with nb_free().
 * On failure a call returns 0 / NULL and nb_last_error() says why.
 */
#ifndef NODEBUD_H
#define NODEBUD_H

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32) && defined(NB_BUILD)
#define NB_API __declspec(dllexport)
#elif defined(_WIN32)
#define NB_API __declspec(dllimport)
#else
#define NB_API __attribute__((visibility("default")))
#endif

NB_API const char* nb_version(void);
NB_API const char* nb_last_error(void);
NB_API void nb_set_error(const char* message);
NB_API void nb_free(char* s);
NB_API char* nb_alloc(int size);  /* for hosts that pass strings by pointer, e.g. WebAssembly */

/* Race config, all keys optional:
 * {"task":"lights|recite|custom", "mode":"teacher|reward", "seed":1, "cap":29, "eden_start":6|"same",
 *  "lr":0.01, "std_schedule":"decay|constant", "fair":true, "control":false, "max_lessons":0,
 *  "ideas":{"budding":true,...}, "dataset":{"name":"...", "examples":[{"x":[...], "y":0}]}} */
NB_API int nb_race_new(const char* config_json);   /* handle > 0, or 0 on error */
NB_API void nb_race_free(int race);
NB_API int nb_race_step(int race, int lessons);    /* lessons run, -1 bad handle; keeps training after the finish */
NB_API char* nb_race_state(int race, const char* detail);  /* detail: "summary", "view" or "full" */
NB_API char* nb_race_dna(int race);                         /* Eden's DNA as plain text */
NB_API char* nb_race_instruct(int race, const char* instructions);  /* run DNA instructions on Eden */
NB_API char* nb_race_predict(int race, const char* input_json);    /* {"x":[...]} or {"key":"0101100000"} */
NB_API char* nb_race_teach(int race, const char* lessons_json);    /* {"examples":[{"x":[...],"y":3}]} */
/* Change a running race without restarting it: {"ideas":{"sleep":false}, "fair":true, "task":"recite"} */
NB_API char* nb_race_settings(int race, const char* settings_json);
NB_API char* nb_batch(const char* request_json);  /* {"config":{...}, "seeds":[1,2,...], "threads":4} */

#ifdef __cplusplus
}
#endif
#endif
