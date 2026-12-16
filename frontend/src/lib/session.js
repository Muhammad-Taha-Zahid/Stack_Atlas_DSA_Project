// session.js - remembers the last search of this visit, so the "How it works" page
// can replay the visitor's own query. Lives only in memory (gone after a reload).

export const session = { lastQuery: "" };
