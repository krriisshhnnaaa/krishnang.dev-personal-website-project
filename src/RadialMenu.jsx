import React, { useState } from "react";
import "../CSS/radial-menu.css";

/**
 * Compact Radial Action Menu
 * Specification: agy.info (action NOW)
 *
 * A dark circular + button anchors the centre; four tiny actions begin stacked
 * behind it, then orbit outward in cardinal directions on hover with an overshooting
 * spring transition.
 *
 * North = open connect.html
 * East  = open users/index.html
 * South = open game.html
 * West  = open shop/shop.html
 */
export function RadialMenu({ basePath = "" }) {
  const [active, setActive] = useState(false);

  const connectPath = basePath ? `${basePath}forms/connect.html` : "forms/connect.html";
  const usersPath = basePath ? `${basePath}users/index.html` : "users/index.html";
  const gamePath = basePath ? `${basePath}fun/game/game.html` : "fun/game/game.html";
  const shopPath = basePath ? `${basePath}shop/shop.html` : "shop/shop.html";

  return (
    <div className="radial-menu-container">
      <nav
        className={`menu ${active ? "active" : ""}`}
        aria-label="Radial action menu"
        onMouseLeave={() => setActive(false)}
      >
        {/* Central Anchor: Dark circular + button */}
        <button
          type="button"
          className="center-btn"
          aria-label="Toggle navigation actions"
          title="Quick Navigation Actions"
          onClick={() => setActive((prev) => !prev)}
        >
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor">
            <line x1="12" y1="5" x2="12" y2="19" />
            <line x1="5" y1="12" x2="19" y2="12" />
          </svg>
        </button>

        {/* North: Open connect.html */}
        <a
          href={connectPath}
          className="action action-n"
          aria-label="CONNECT WITH ME"
          title="CONNECT WITH ME"
        >
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
            <path d="M4 4h16c1.1 0 2 .9 2 2v12c0 1.1-.9 2-2 2H4c-1.1 0-2-.9-2-2V6c0-1.1.9-2 2-2z" />
            <polyline points="22,6 12,13 2,6" />
          </svg>
          <span className="tooltip">CONNECT WITH ME</span>
        </a>

        {/* East: Open users/index.html */}
        <a
          href={usersPath}
          className="action action-e"
          aria-label="Users"
          title="Users"
        >
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="1.5">
            <path d="M20 21v-2a4 4 0 0 0-4-4H8a4 4 0 0 0-4 4v2" />
            <circle cx="12" cy="7" r="4" />
          </svg>
          <span className="tooltip">Users</span>
        </a>

        {/* South: Open game.html */}
        <a
          href={gamePath}
          className="action action-s"
          aria-label="GAMES"
          title="GAMES"
        >
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
            <polygon points="5 3 19 12 5 21 5 3" />
          </svg>
          <span className="tooltip">GAMES</span>
        </a>

        {/* West: Open shop/shop.html */}
        <a
          href={shopPath}
          className="action action-w"
          aria-label="SHOP"
          title="SHOP"
        >
          <svg viewBox="0 0 24 24" fill="none" stroke="currentColor" strokeWidth="2">
            <path d="M6 2L3 6v14a2 2 0 0 0 2 2h14a2 2 0 0 0 2-2V6l-3-4z" />
            <line x1="3" y1="6" x2="21" y2="6" />
            <path d="M16 10a4 4 0 0 1-8 0" />
          </svg>
          <span className="tooltip">SHOP</span>
        </a>
      </nav>
    </div>
  );
}

export default RadialMenu;
