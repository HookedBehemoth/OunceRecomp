/* hr.spine_check: a function libs replaces runs twice on the same arguments, and the NVN calls of the two are compared.
   1. The game's version (SPINE_CHECK_GAME): its calls are written down and made. The picture is the game's.
   2. libs' version (SPINE_CHECK_DRY): its command buffer calls are written down, not made.
   A patch:
       const int checked = spine_check_game("name", queue, holder, pass, out);          (arguments that are not there: 0)
       if (checked) {
           guest_orig(...);
           spine_check_dry();
       }
       api->...;
       if (checked) spine_check_end();
   While 1 runs frame_spine() is NULL, so what it calls is the game's too.
   For 2 the holder, the pass's first view (+0xe) and *out are as before 1; after it they are as 1 left them.
   Not put back: a view's "queries drawn" bit (other jobs of the view set it too): 2 has no queries if 1 drew them,
   counted as calls of the game alone; what game callbacks write (frame ring memory: counted as moved buffers), the arena cursors, the key
   record's triangle sum, query slot flags. Once-only work of 1 missing in 2 is
   counted as calls of the game alone, named in the log.
   What is compared: each call's name, values and the arrays it points to. NOT the contents of the uniform and storage
   buffers it binds (only their addresses). What libs itself writes while it records, the environment block, is compared
   byte by byte (spine_check_memory_*, below) */
#pragma once
#include <stdint.h>
enum { SPINE_CHECK_OFF, SPINE_CHECK_DRY, SPINE_CHECK_GAME };
int spine_check_control(void);   /* hr.spine_check: 2: a render job's two versions are both the game's, 3: both libs' (nothing else is checked) */
int spine_check_mode(void);   /* (of this thread) */
int spine_check_game(const char *what, uint64_t queue, uint64_t holder, uint64_t pass, uint64_t out);   /* 1: the check began */
void spine_check_keep(void *memory, uint32_t size);   /* (after spine_check_game: memory that is before 2 as before 1, up to 256 bytes) */
void spine_check_keep_lock(uint32_t offset);   /* (the memory kept last: the word at offset has a lock in its highest bit, which is never put back) */
void spine_check_dry(void);
int spine_check_end(void);   /* 1: the runs differ */
int spine_check_shared(void);   /* (of the kept memory: how many places another thread had kept at the same time) */
void spine_check_print_kept(void);
void spine_check_result(const char *what, uint32_t libs, uint32_t game);   /* (what the two returned) */
void spine_check_shape(const char *name);   /* (the calls that follow draw it) */
int spine_check_skips_mutex(const void *mutex);   /* (a copied object's) */

/* Memory that a function writes, compared: the game's version writes it, then libs' (the game's bytes are put back).
   if (!spine_check_memory_game(data, size)) -> only libs' runs; else guest_orig, spine_check_memory_libs, libs', spine_check_memory_end */
int spine_check_memory_game(uint64_t data, uint32_t size);
void spine_check_memory_libs(void);
void spine_check_memory_end(const char *what);
/* The same for several places, each of any size (a thread's at a time): the game's version, the places put back, libs'
   version; the state stays as the game left it when they differ.
   if (!spine_check_state_begin()) -> only libs' runs; else spine_check_state_add for each place, guest_orig,
   spine_check_state_libs, libs', spine_check_state_end */
int spine_check_state_begin(void);
void spine_check_state_add(const char *name, uint64_t data, uint32_t size);
/* (after the game's run: an array of pointers to objects that both versions allocate; the objects are compared, not the pointers) */
void spine_check_state_follow(const char *name, uint64_t array, uint32_t count);
void spine_check_state_libs(void);
int spine_check_state_is_second(void);   /* libs' version runs, after the game's */
void spine_check_state_end(const char *what);
/* The other check, for a pass that cannot run twice in a frame: the game's version runs in one frame and libs' in the next.
   Both write down their NVN calls, all of which are made. Compared: the calls' names in order, and the arguments that are
   no addresses (small numbers), and the data of UpdateUniformBuffer and ClearColor.
   Not what is written into the uniform ring.
       const int alternate = spine_alternate_begin("name");   (0: off; 1: run the game's; 2: run libs')
       if (alternate == 1) guest_orig(...); else api->...;
       if (alternate) spine_alternate_end();   */
int spine_alternate_begin(const char *what);
int spine_alternate_begin_for(const char *what, uint64_t key);   /* one comparison for each key: a function several threads run */
void spine_alternate_end(void);
int spine_alternate_pause(const char *what);   /* 1: the calls that follow are not compared, when what is the one running */
void spine_alternate_resume(void);
