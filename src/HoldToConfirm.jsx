import React, { useState, useRef, useEffect, useCallback } from "react";
import "./HoldToConfirm.css";

export function HoldToConfirm({ onConfirm, ms = 1000, label = "Download resume" }) {
  const [holding, setHolding] = useState(false);
  const [done, setDone] = useState(false);
  const [progress, setProgress] = useState(0);

  const rafRef = useRef(null);
  const resetTimerRef = useRef(null);
  const startTimeRef = useRef(0);
  const activeRef = useRef(false);

  const stopAnimation = useCallback(() => {
    if (rafRef.current !== null) {
      cancelAnimationFrame(rafRef.current);
      rafRef.current = null;
    }
  }, []);

  useEffect(() => {
    return () => {
      stopAnimation();
      if (resetTimerRef.current) {
        clearTimeout(resetTimerRef.current);
      }
    };
  }, [stopAnimation]);

  const finishDownload = useCallback(() => {
    stopAnimation();
    activeRef.current = false;
    setHolding(false);
    setProgress(100);
    setDone(true);

    if (typeof onConfirm === "function") {
      onConfirm();
    }

    if (resetTimerRef.current) {
      clearTimeout(resetTimerRef.current);
    }
    resetTimerRef.current = setTimeout(() => {
      setDone(false);
      setProgress(0);
    }, 2000);
  }, [onConfirm, stopAnimation]);

  const startHold = useCallback(
    (e) => {
      if (e && typeof e.button === "number" && e.button !== 0) return;
      if (activeRef.current || done) return;

      if (resetTimerRef.current) {
        clearTimeout(resetTimerRef.current);
        resetTimerRef.current = null;
      }

      activeRef.current = true;
      startTimeRef.current = performance.now();
      setDone(false);
      setHolding(true);
      setProgress(0);

      const tick = (now) => {
        if (!activeRef.current) return;
        const elapsed = now - startTimeRef.current;
        const pct = Math.min(100, Math.round((elapsed / ms) * 100));
        setProgress(pct);

        if (elapsed >= ms) {
          finishDownload();
          return;
        }
        rafRef.current = requestAnimationFrame(tick);
      };

      rafRef.current = requestAnimationFrame(tick);
    },
    [done, finishDownload, ms]
  );

  const cancelHold = useCallback(() => {
    if (!activeRef.current) return;
    activeRef.current = false;
    stopAnimation();
    setHolding(false);
    setProgress(0);
  }, [stopAnimation]);

  const handleKeyDown = (e) => {
    if ((e.key === " " || e.key === "Enter") && !e.repeat) {
      e.preventDefault();
      startHold();
    }
  };

  const handleKeyUp = (e) => {
    if (e.key === " " || e.key === "Enter") {
      e.preventDefault();
      cancelHold();
    }
  };

  let btnClass = "hold-rect-btn";
  if (done) btnClass += " done";
  else if (holding) btnClass += " holding";

  return (
    <button
      type="button"
      className={btnClass}
      onPointerDown={startHold}
      onPointerUp={cancelHold}
      onPointerLeave={cancelHold}
      onPointerCancel={cancelHold}
      onKeyDown={handleKeyDown}
      onKeyUp={handleKeyUp}
      aria-label={`${label} (hold to download)`}
      title="Hold to download resume.pdf"
    >
      <span
        className="hold-rect-fill"
        style={{ width: `${progress}%` }}
        aria-hidden="true"
      />
      <span className="hold-rect-content">
        <span>
          {done
            ? "Downloaded 100%"
            : holding
              ? `Downloading ${progress}%`
              : label}
        </span>
        {!holding && !done && (
          <svg
            className="w-4 h-4"
            fill="none"
            stroke="currentColor"
            strokeWidth="1.5"
            viewBox="0 0 24 24"
            aria-hidden="true"
          >
            <path
              strokeLinecap="round"
              strokeLinejoin="round"
              d="M3 16.5v2.25A2.25 2.25 0 0 0 5.25 21h13.5A2.25 2.25 0 0 0 21 18.25V16.5M16.5 12 12 16.5m0 0L7.5 12m4.5 4.5V3"
            />
          </svg>
        )}
      </span>
    </button>
  );
}

export default HoldToConfirm;
