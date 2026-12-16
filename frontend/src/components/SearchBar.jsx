// SearchBar.jsx - the search box with live autocomplete.
// Owner: Member 1 - Muhammad Muthar
//
// While the user types we ask /api/autocomplete for suggestions (after a
// 60 ms pause, and cancelling the previous request so old answers never
// overwrite newer ones).  Arrow keys move through the list, Enter searches,
// Escape closes it.

import { useEffect, useLayoutEffect, useRef, useState } from "react";
import { autocomplete } from "../api.js";

export default function SearchBar({ initialQuery = "", semantic, onSemanticChange, onSearch, large }) {
  const [text, setText] = useState(initialQuery);
  const [suggestions, setSuggestions] = useState([]);
  const [highlighted, setHighlighted] = useState(-1);
  const [open, setOpen] = useState(false);
  const [latency, setLatency] = useState(null);
  const typedByUser = useRef(false);
  const itemRefs = useRef([]);                 // the <li> of every suggestion
  const [bar, setBar] = useState(null);        // the one sliding highlight bar: {top, height, instant}

  useEffect(() => setText(initialQuery), [initialQuery]);

  useEffect(() => {
    if (!typedByUser.current || !text.trim()) {
      setSuggestions([]);
      return;
    }
    const controller = new AbortController();
    const timer = setTimeout(async () => {
      try {
        const started = performance.now();
        const data = await autocomplete(text, controller.signal);
        setLatency({ server: data.took_ms, total: performance.now() - started });
        setSuggestions(data.suggestions);
        setHighlighted(-1);
        setOpen(true);
      } catch {
        /* cancelled or offline: just show nothing */
      }
    }, 60);
    return () => {
      clearTimeout(timer);
      controller.abort();
    };
  }, [text]);

  function submit(value) {
    const query = value.trim();
    if (!query) return;
    typedByUser.current = false;
    setText(query);
    setOpen(false);
    onSearch(query);
  }

  function onKeyDown(event) {
    if (event.key === "ArrowDown" && suggestions.length) {
      event.preventDefault();
      setOpen(true);
      setHighlighted((h) => (h + 1) % suggestions.length);
    } else if (event.key === "ArrowUp" && suggestions.length) {
      event.preventDefault();
      setHighlighted((h) => (h <= 0 ? suggestions.length - 1 : h - 1));
    } else if (event.key === "Enter") {
      event.preventDefault();
      submit(open && highlighted >= 0 ? suggestions[highlighted].text : text);
    } else if (event.key === "Escape") {
      setOpen(false);
    }
  }

  const showList = open && suggestions.length > 0;

  // Put the highlight bar behind the highlighted suggestion (CSS slides it there).
  useLayoutEffect(() => {
    const item = showList && highlighted >= 0 ? itemRefs.current[highlighted] : null;
    setBar((old) => item
      ? { top: item.offsetTop, height: item.offsetHeight, instant: !old }   // first time: appear in place
      : null);
  }, [showList, highlighted, suggestions]);

  return (
    <div className={`searchbar ${large ? "searchbar-large" : ""}`}>
      <div className={`search-box ${showList ? "with-list" : ""}`}>
        <svg className="search-icon" viewBox="0 0 24 24" aria-hidden="true">
          <circle cx="11" cy="11" r="7" fill="none" stroke="currentColor" strokeWidth="2" />
          <path d="M20 20l-4-4" stroke="currentColor" strokeWidth="2" strokeLinecap="round" />
        </svg>
        <input
          value={text}
          autoFocus={large}
          placeholder="Search questions and answers across the atlas…"
          aria-label="Search"
          role="combobox"
          aria-expanded={showList}
          aria-controls="suggestion-list"
          aria-autocomplete="list"
          aria-activedescendant={showList && highlighted >= 0 ? `suggestion-${highlighted}` : undefined}
          onChange={(e) => {
            typedByUser.current = true;
            setText(e.target.value);
          }}
          onKeyDown={onKeyDown}
          onFocus={() => suggestions.length && setOpen(true)}
          onBlur={() => setTimeout(() => setOpen(false), 150)}
        />
        {text && (
          <button className="clear" aria-label="Clear" onClick={() => { setText(""); setSuggestions([]); }}>
            ×
          </button>
        )}
        <button className="search-button" onClick={() => submit(text)}>Search</button>

        {showList && (
          <ul className="suggestions" role="listbox" id="suggestion-list">
            <li role="presentation" aria-hidden="true"
                className={`suggestion-bar ${bar ? "on" : ""} ${bar?.instant ? "instant" : ""}`}
                style={bar ? { transform: `translateY(${bar.top}px)`, height: bar.height } : undefined} />
            {suggestions.map((s, i) => (
              <li
                key={s.text}
                id={`suggestion-${i}`}
                ref={(el) => (itemRefs.current[i] = el)}
                style={{ "--i": Math.min(i, 8) }}
                role="option"
                aria-selected={i === highlighted}
                className={i === highlighted ? "highlighted" : ""}
                onMouseDown={() => submit(s.text)}
                onMouseEnter={() => setHighlighted(i)}
              >
                <span className={`suggestion-icon ${s.source}`}>
                  {s.source === "history" ? "↺" : s.source === "phrase" ? "❝" : "⌕"}
                </span>
                <SuggestionText typed={text} full={s.text} />
              </li>
            ))}
            {latency && (
              <li className="suggestion-latency" aria-hidden="true">
                suggested in {latency.server.toFixed(2)} ms on the server · {latency.total.toFixed(0)} ms round trip
              </li>
            )}
          </ul>
        )}
      </div>

      <label className="semantic-toggle" title="Also match words with a similar meaning (GloVe word vectors)">
        <input type="checkbox" checked={semantic} onChange={(e) => onSemanticChange(e.target.checked)} />
        <span className="switch" />
        Semantic search
      </label>
    </div>
  );
}

// Shows the part the user already typed normally and the completion in bold.
function SuggestionText({ typed, full }) {
  const prefix = typed.toLowerCase().trimStart();
  if (full.startsWith(prefix)) {
    return (
      <span>
        {full.slice(0, prefix.length)}
        <b>{full.slice(prefix.length)}</b>
      </span>
    );
  }
  return <span>{full}</span>;
}
