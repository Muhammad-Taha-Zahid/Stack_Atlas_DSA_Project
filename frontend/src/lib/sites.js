// sites.js - the ten Stack Exchange sites of the atlas: a short label and a colour for each.
// The keys are the folder names used by the engine (see SITES in config.h).

export const SITES = {
  cs:                  { name: "Computer Science",     short: "CS",     color: "#1d4ed8" },
  softwareengineering: { name: "Software Engineering", short: "SWE",    color: "#0284c7" },
  biology:             { name: "Biology",              short: "Bio",    color: "#0f766e" },
  chemistry:           { name: "Chemistry",            short: "Chem",   color: "#4f46e5" },
  history:             { name: "History",              short: "Hist",   color: "#1e3a8a" },
  philosophy:          { name: "Philosophy",           short: "Phil",   color: "#6366f1" },
  law:                 { name: "Law",                  short: "Law",    color: "#0369a1" },
  academia:            { name: "Academia",             short: "Acad",   color: "#2563eb" },
  travel:              { name: "Travel",               short: "Travel", color: "#0891b2" },
  cooking:             { name: "Seasoned Advice",      short: "Cook",   color: "#3b82f6" },
  user:                { name: "Added by you",         short: "You",    color: "#64748b" },
};

export const siteColor = (key) => (SITES[key] ? SITES[key].color : "#64748b");
export const siteName = (key, fallback) => (SITES[key] ? SITES[key].name : fallback || key);
