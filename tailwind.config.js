/** @type {import('tailwindcss').Config} */
module.exports = {
  content: [
    "./index.html",
    "./src/**/*.{js,jsx}",
    "./Interactive-Elements/**/*.js",
    "./*.js",
    "./CSS/**/*.css",
    "./blog/**/*.md"
  ],
  darkMode: 'class',
  theme: {
    extend: {
      colors: {
        ink: {
          deep: '#e9e6de',
          page: '#f5f3ed',
          card: '#ffffff',
          raised: '#fafaf7',
          hover: '#ebe8e0',
          border: 'rgba(22, 22, 20, 0.10)',
          'border-strong': 'rgba(22, 22, 20, 0.20)',
          text: '#161614',
          secondary: '#46453f',
          muted: '#6f6e67',
          accent: '#1f4e34',
          'accent-hover': '#183e29',
          positive: '#248a57',
          negative: '#b9382c',
        },
        brand: {
          bg: '#f5f3ed',
          surface: '#ffffff',
          card: '#ffffff',
          border: 'rgba(22, 22, 20, 0.10)',
          raised: '#fafaf7',
          accent: '#1f4e34',
        },
        slate: {
          50: '#f8fafc',
          100: '#f0f4fc',
          200: '#dbe6f8',
          300: '#b8cced',
          400: '#8ba8d4',
          500: '#5c82ba',
          600: '#3a639b',
          700: '#264a7c',
          800: '#19355b',
          900: '#10223a',
          950: '#0b0d14',
        }
      },
      fontFamily: {
        sans: ['Inter', 'system-ui', '-apple-system', 'BlinkMacSystemFont', '"Segoe UI"', 'sans-serif'],
        mono: ['"JetBrains Mono"', '"Fira Code"', 'monospace']
      },
      boxShadow: {
        'subtle': '0 4px 14px -4px rgba(22, 22, 20, 0.08)',
        'elevated': '0 18px 42px -18px rgba(22, 22, 20, 0.16)',
      },
      transitionTimingFunction: {
        'unslop': 'cubic-bezier(0.22, 1, 0.36, 1)',
      }
    },
  },
  plugins: [],
}
