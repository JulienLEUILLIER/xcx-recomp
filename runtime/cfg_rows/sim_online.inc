// Game tab, group Online: simulated online (sim_online.c, sim_text.c). Rows: runtime/cfg_rows/README.md.
CFG_ROW("ONLINE_MODE", "game", "simulated", "off|simulated|coop|hybrid", RESTART)   // sim_online.c: the Online row
CFG_ROW("SIM_ONLINE", NULL, "1", "0|1", RESTART)   // the patch set's key; online_mode decides (online_owners_init)
