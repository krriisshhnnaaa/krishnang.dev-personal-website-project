(function (global) {
    'use strict';

    const FRAME_INTERVAL_MS = 350;

    // Converted from the Python ASCII loop:
    // frames = [frame0, frame1], time.sleep(0.35)
    const FRAMES = [
        [
            '      o',
            '     /|\\  hi!',
            '     / \\'
        ].join('\n'),
        [
            '     \\o/',
            '      |   hi!',
            '     / \\'
        ].join('\n')
    ];

    let activeTimerId = null;
    let activeStage = null;

    function stopTerminalAnimation() {
        if (activeTimerId !== null) {
            clearInterval(activeTimerId);
            activeTimerId = null;
        }
        activeStage = null;
    }

    /**
     * Mounts and continuously plays the 2-frame waving ASCII animation
     * inside the terminal widget without overwriting interactive output.
     */
    function initTerminalAnimations(options = {}) {
        const containerSelector = options.containerSelector || '#terminal-widget';
        const bodySelector = options.bodySelector || '.terminal-body';

        const container = document.querySelector(containerSelector)
            || document.querySelector('.terminal-card')
            || document.querySelector('.terminal');

        if (!container) {
            stopTerminalAnimation();
            return null;
        }

        const body = container.querySelector(bodySelector) || container;
        let stageWrapper = body.querySelector('.terminal-animation-stage');
        let framePre = stageWrapper ? stageWrapper.querySelector('.terminal-animation-frame') : null;

        if (activeStage && activeStage === framePre && document.body.contains(activeStage) && activeTimerId !== null) {
            return { stop: stopTerminalAnimation, stage: activeStage };
        }

        stopTerminalAnimation();

        if (!stageWrapper) {
            stageWrapper = document.createElement('div');
            stageWrapper.className = 'terminal-animation-stage';
            stageWrapper.setAttribute('aria-hidden', 'true');

            framePre = document.createElement('pre');
            framePre.className = 'terminal-animation-frame';

            stageWrapper.appendChild(framePre);

            const outputArea = body.querySelector('.terminal-output');
            if (outputArea) {
                body.insertBefore(stageWrapper, outputArea);
            } else {
                body.prepend(stageWrapper);
            }
        }

        let frameIndex = 0;
        framePre.textContent = FRAMES[frameIndex];

        activeStage = framePre;
        activeTimerId = global.setInterval(() => {
            if (!document.body.contains(framePre)) {
                stopTerminalAnimation();
                return;
            }
            frameIndex = (frameIndex + 1) % FRAMES.length;
            framePre.textContent = FRAMES[frameIndex];
        }, FRAME_INTERVAL_MS);

        return {
            stop: stopTerminalAnimation,
            stage: framePre
        };
    }

    if (typeof global !== 'undefined') {
        global.initTerminalAnimations = initTerminalAnimations;
        global.stopTerminalAnimation = stopTerminalAnimation;
    }

    if (typeof module !== 'undefined' && module.exports) {
        module.exports = { initTerminalAnimations, stopTerminalAnimation, FRAMES };
    }
})(typeof window !== 'undefined' ? window : this);
