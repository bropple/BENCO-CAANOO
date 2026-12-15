/* The profile-using build (tools/pgo.sh use): compiled from the same source as
   the profile-collecting one (-DPGO_GEN), so every function's flow matches its
   counts; libgcov isn't linked, and its one call (before an exec) does nothing.
   In a file of its own so it isn't inlined before the counts are read. */
void __gcov_dump(void);
void __gcov_dump(void) {}
