import { snowGlobe } from "snowdust";
import { SakuraRain } from "sakura-rain";

const DEFAULT_FALLBACK_API = "http://127.0.0.1:8080";
const VALID_STYLES = new Set(["none", "snowdust", "sakura-rain"]);

let activeStyle = "none";
let activeInstance = null;

function normalizeStyle(style) {
  if (typeof style !== "string") return "none";
  const s = style.trim().toLowerCase();
  return VALID_STYLES.has(s) ? s : "none";
}

/**
 * Destroy any running particle effect (snowdust or sakura-rain).
 */
export function clearStyle() {
  if (activeInstance && typeof activeInstance.destroy === "function") {
    try {
      activeInstance.destroy();
    } catch (e) {
      // Ignore cleanup errors on already-detached elements
    }
  }
  activeInstance = null;
  activeStyle = "none";
}

/**
 * Apply a page particle effect ('none' | 'snowdust' | 'sakura-rain').
 * Idempotent when the requested style is already active.
 */
export function applyStyle(style) {
  const next = normalizeStyle(style);
  if (next === activeStyle && (next === "none" || activeInstance)) {
    return;
  }

  clearStyle();

  if (next === "snowdust") {
    activeInstance = snowGlobe({
      count: 110,
      color: "#8ba8d4",
      size: [7, 22],
      speed: 0.9,
      wind: 0.15,
      shake: true,
      pileUp: true,
      glow: true,
      zIndex: 35,
      respectReducedMotion: true,
    });
    activeStyle = "snowdust";
  } else if (next === "sakura-rain") {
    activeInstance = new SakuraRain({
      count: 75,
      speed: 1,
      wind: 0.2,
      size: [12, 24],
      zIndex: 35,
      interactive: true,
      respectReducedMotion: true,
    });
    activeStyle = "sakura-rain";
  }
}

function getQueryApiOverride() {
  try {
    const params = new URLSearchParams(window.location.search);
    const raw = params.get("api");
    return raw ? raw.replace(/\/+$/, "") : "";
  } catch (e) {
    return "";
  }
}

async function fetchCurrentUser(baseUrl) {
  try {
    const res = await fetch(`${baseUrl}/api/auth/me`, {
      method: "GET",
      credentials: "include",
    });
    if (res.status === 401) {
      return { reached: true, user: null };
    }
    if (!res.ok) {
      return { reached: false, user: null };
    }
    const data = await res.json();
    if (data && data.ok && data.user) {
      return { reached: true, user: data.user };
    }
    return { reached: true, user: null };
  } catch (e) {
    return { reached: false, user: null };
  }
}

/**
 * Probe the Drogon backend for the current session user and apply
 * their page style globally if apply_to_all is enabled for that account.
 */
export async function initGlobalUserStyle() {
  const override = getQueryApiOverride();
  let result = null;

  if (override) {
    result = await fetchCurrentUser(override);
  } else {
    if (window.location.protocol !== "file:") {
      result = await fetchCurrentUser("");
    }
    if (!result || !result.reached) {
      result = await fetchCurrentUser(DEFAULT_FALLBACK_API);
    }
  }

  const prefs = result && result.user && result.user.preferences;
  if (prefs && prefs.apply_to_all === true && prefs.page_style && prefs.page_style !== "none") {
    applyStyle(prefs.page_style);
  } else {
    clearStyle();
  }
}

if (typeof window !== "undefined") {
  window.UserEffects = {
    applyStyle,
    clearStyle,
    initGlobalUserStyle,
    getActiveStyle: () => activeStyle,
  };

  const onReady = () => {
    const body = document.body;
    if (body && body.dataset && body.dataset.userEffectsManual === "true") {
      return;
    }
    initGlobalUserStyle();
  };

  if (document.readyState === "loading") {
    document.addEventListener("DOMContentLoaded", onReady);
  } else {
    onReady();
  }
}
