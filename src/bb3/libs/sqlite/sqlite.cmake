# The compile options of SQLite, included by every build that has sqlite3.c.

set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/sqlite3.c" PROPERTIES
    COMPILE_DEFINITIONS "SQLITE_OMIT_LOAD_EXTENSION;SQLITE_DEFAULT_MEMSTATUS=0;SQLITE_DQS=0")
