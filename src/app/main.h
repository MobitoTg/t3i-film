#ifndef T3I_MAIN_H
#define T3I_MAIN_H

enum { TF_OK = 0, TF_SAFE = 1, TF_NO_CARD = 2 };

/* Body of the tf_ui task. frames < 0 draws forever; a count is for host tests. */
int tf_run(int frames);

#endif
