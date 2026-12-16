// App.jsx - the frame of the app (left rail, page) and simple routing.
//
// "Routing" = which page to show.  We keep it in the part of the address after #,
// e.g.  #/search?q=git&page=2   or   #/add   so the Back button and shared links work,
// without an extra library.

import { useEffect, useState } from "react";
import SearchPage from "./pages/SearchPage.jsx";
import AddPage from "./pages/AddPage.jsx";
import { LogoMark, Wordmark } from "./components/Logo.jsx";

const tabOf = (path) => (path.startsWith("/add") ? "add" : "search");

function readRoute() {
  const hash = window.location.hash.slice(1) || "/";
  const [path, queryString = ""] = hash.split("?");
  return { path, params: new URLSearchParams(queryString) };
}

export function navigate(path, params) {
  const query = params ? `?${new URLSearchParams(params)}` : "";
  window.location.hash = `${path}${query}`;
}

export default function App() {
  const [route, setRoute] = useState(readRoute());

  useEffect(() => {
    const onChange = () => { setRoute(readRoute()); window.scrollTo(0, 0); };
    window.addEventListener("hashchange", onChange);
    return () => window.removeEventListener("hashchange", onChange);
  }, []);

  const tab = tabOf(route.path);

  return (
    <div className="app">
      <header className="nav">
        <a href="#/" className="nav-brand" aria-label="StackAtlas home">
          <LogoMark size={30} />
          <Wordmark />
        </a>
        <nav className="nav-links" aria-label="Main">
          <a href="#/" className={tab === "search" ? "active" : ""}>Search</a>
          <a href="#/add" className={tab === "add" ? "active" : ""}>Contribute</a>
        </nav>
      </header>

      <main className="page">
        {tab === "search" && <SearchPage params={route.params} />}
        {tab === "add" && <AddPage />}
      </main>

      <footer className="footer">
        Questions and answers come from ten{" "}
        <a href="https://stackexchange.com" target="_blank" rel="noopener noreferrer">Stack Exchange</a> sites and are
        licensed <a href="https://creativecommons.org/licenses/by-sa/4.0/" target="_blank" rel="noopener noreferrer">CC BY-SA</a>;
        every result links to the original and its author. StackAtlas · CS-250 Data Structures &amp; Algorithms, NUST SEECS.
      </footer>
    </div>
  );
}
