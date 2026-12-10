(function () {
    'use strict';

    const DEFAULT_FALLBACK_API = 'http://127.0.0.1:8080';

    const tabLogin = document.getElementById('tabLogin');
    const tabSignup = document.getElementById('tabSignup');
    const loginForm = document.getElementById('loginForm');
    const signupForm = document.getElementById('signupForm');
    const authCard = document.getElementById('authCard');
    const profileCard = document.getElementById('profileCard');
    const authAlert = document.getElementById('authAlert');
    const profileAlert = document.getElementById('profileAlert');
    const profileUpdateForm = document.getElementById('profileUpdateForm');
    const profileSaveBtn = document.getElementById('profileSaveBtn');
    const refreshProfileBtn = document.getElementById('refreshProfileBtn');
    const backendStatus = document.getElementById('backendStatus');
    const backendStatusText = document.getElementById('backendStatusText');
    const loginSubmitBtn = document.getElementById('loginSubmitBtn');
    const signupSubmitBtn = document.getElementById('signupSubmitBtn');
    const logoutBtn = document.getElementById('logoutBtn');

    let apiBase = '';

    function getQueryApiOverride() {
        try {
            const params = new URLSearchParams(window.location.search);
            const raw = params.get('api');
            return raw ? raw.replace(/\/+$/, '') : '';
        } catch (e) {
            return '';
        }
    }

    async function probeBackend(baseUrl) {
        try {
            const res = await fetch(`${baseUrl}/api/health`, {
                method: 'GET',
                credentials: 'include'
            });
            if (!res.ok) return false;
            const data = await res.json();
            return Boolean(data && data.ok);
        } catch (e) {
            return false;
        }
    }

    async function resolveApiBase() {
        const override = getQueryApiOverride();
        if (override) {
            const ok = await probeBackend(override);
            apiBase = override;
            setBackendBadge(ok, ok ? `Drogon online (${override})` : `Drogon offline (${override})`);
            return ok;
        }

        if (window.location.protocol !== 'file:') {
            const sameOriginOk = await probeBackend('');
            if (sameOriginOk) {
                apiBase = '';
                setBackendBadge(true, 'Drogon online');
                return true;
            }
        }

        const fallbackOk = await probeBackend(DEFAULT_FALLBACK_API);
        if (fallbackOk) {
            apiBase = DEFAULT_FALLBACK_API;
            setBackendBadge(true, `Drogon online (${DEFAULT_FALLBACK_API})`);
            return true;
        }

        apiBase = window.location.protocol === 'file:' ? DEFAULT_FALLBACK_API : '';
        setBackendBadge(false, 'Drogon backend offline');
        return false;
    }

    function setBackendBadge(online, text) {
        backendStatus.classList.toggle('online', online);
        backendStatus.classList.toggle('offline', !online);
        backendStatusText.textContent = text;
    }

    function showAlert(message, type) {
        authAlert.textContent = message;
        authAlert.className = `alert-box show ${type}`;
    }

    function clearAlert() {
        authAlert.textContent = '';
        authAlert.className = 'alert-box';
    }

    function showProfileAlert(message, type) {
        if (!profileAlert) return;
        profileAlert.textContent = message;
        profileAlert.className = `alert-box show ${type}`;
    }

    function clearProfileAlert() {
        if (!profileAlert) return;
        profileAlert.textContent = '';
        profileAlert.className = 'alert-box';
    }

    function switchTab(mode) {
        clearAlert();
        const isLogin = mode === 'login';
        tabLogin.setAttribute('aria-selected', String(isLogin));
        tabSignup.setAttribute('aria-selected', String(!isLogin));
        loginForm.classList.toggle('hidden', !isLogin);
        signupForm.classList.toggle('hidden', isLogin);
    }

    function renderUser(user) {
        const displayName = user.display_name || user.username || 'User';
        const initials = displayName.trim().slice(0, 2).toUpperCase() || 'U';

        document.getElementById('profileAvatar').textContent = initials;
        document.getElementById('profileDisplayName').textContent = displayName;
        document.getElementById('profileUsername').textContent = `@${user.username || 'user'}`;
        document.getElementById('profileId').textContent = `#${user.id ?? '—'}`;
        document.getElementById('profileEmail').textContent = user.email || 'Not set';
        document.getElementById('profileCreated').textContent = user.created_at || '—';
        document.getElementById('profileLastLogin').textContent = user.last_login_at || 'Just now';

        const editDisplay = document.getElementById('editDisplayName');
        const editEmail = document.getElementById('editEmail');
        if (editDisplay) editDisplay.value = user.display_name || '';
        if (editEmail) editEmail.value = user.email || '';

        authCard.classList.add('hidden');
        profileCard.classList.remove('hidden');
    }

    function showAuthForms() {
        profileCard.classList.add('hidden');
        authCard.classList.remove('hidden');
    }

    async function apiRequest(path, options = {}) {
        const res = await fetch(`${apiBase}${path}`, {
            credentials: 'include',
            headers: {
                'Content-Type': 'application/json',
                ...(options.headers || {})
            },
            ...options
        });

        let data = null;
        try {
            data = await res.json();
        } catch (e) {
            data = null;
        }
        return { res, data };
    }

    async function checkCurrentSession() {
        try {
            const { res, data } = await apiRequest('/api/auth/me', { method: 'GET' });
            if (res.ok && data && data.ok && data.user) {
                renderUser(data.user);
                return;
            }
        } catch (e) {
            // Fall through to unauthenticated state
        }
        showAuthForms();
    }

    tabLogin.addEventListener('click', () => switchTab('login'));
    tabSignup.addEventListener('click', () => switchTab('signup'));

    document.querySelectorAll('[data-toggle-target]').forEach((btn) => {
        btn.addEventListener('click', () => {
            const input = document.getElementById(btn.getAttribute('data-toggle-target'));
            if (!input) return;
            const show = input.type === 'password';
            input.type = show ? 'text' : 'password';
            btn.textContent = show ? 'Hide' : 'Show';
        });
    });

    loginForm.addEventListener('submit', async (e) => {
        e.preventDefault();
        clearAlert();

        const identifier = document.getElementById('loginIdentifier').value.trim();
        const password = document.getElementById('loginPassword').value;

        if (!identifier || !password) {
            showAlert('Enter your username or email and password.', 'error');
            return;
        }

        loginSubmitBtn.disabled = true;
        loginSubmitBtn.textContent = 'Signing in...';

        try {
            const { res, data } = await apiRequest('/api/auth/login', {
                method: 'POST',
                body: JSON.stringify({ identifier, password })
            });

            if (!res.ok || !data || !data.ok) {
                showAlert((data && data.error) || 'Invalid credentials.', 'error');
                return;
            }

            loginForm.reset();
            renderUser(data.user);
        } catch (err) {
            showAlert('Could not reach the Drogon backend. Start accept_review_server on port 8080.', 'error');
        } finally {
            loginSubmitBtn.disabled = false;
            loginSubmitBtn.textContent = 'Sign in';
        }
    });

    signupForm.addEventListener('submit', async (e) => {
        e.preventDefault();
        clearAlert();

        const username = document.getElementById('signupUsername').value.trim();
        const displayName = document.getElementById('signupDisplayName').value.trim();
        const email = document.getElementById('signupEmail').value.trim();
        const password = document.getElementById('signupPassword').value;
        const confirm = document.getElementById('signupPasswordConfirm').value;

        if (!username || username.length < 3) {
            showAlert('Username must be at least 3 characters.', 'error');
            return;
        }

        if (password.length < 6) {
            showAlert('Password must be at least 6 characters.', 'error');
            return;
        }

        if (password !== confirm) {
            showAlert('Passwords do not match.', 'error');
            return;
        }

        signupSubmitBtn.disabled = true;
        signupSubmitBtn.textContent = 'Creating account...';

        try {
            const { res, data } = await apiRequest('/api/auth/signup', {
                method: 'POST',
                body: JSON.stringify({
                    username,
                    display_name: displayName,
                    email,
                    password
                })
            });

            if (!res.ok || !data || !data.ok) {
                showAlert((data && data.error) || 'Could not create account.', 'error');
                return;
            }

            signupForm.reset();
            renderUser(data.user);
        } catch (err) {
            showAlert('Could not reach the Drogon backend. Start accept_review_server on port 8080.', 'error');
        } finally {
            signupSubmitBtn.disabled = false;
            signupSubmitBtn.textContent = 'Create account';
        }
    });

    if (profileUpdateForm) {
        profileUpdateForm.addEventListener('submit', async (e) => {
            e.preventDefault();
            clearProfileAlert();

            const displayName = document.getElementById('editDisplayName').value.trim();
            const email = document.getElementById('editEmail').value.trim();
            const currentPassword = document.getElementById('editCurrentPassword').value;
            const newPassword = document.getElementById('editNewPassword').value;

            if (newPassword && newPassword.length < 6) {
                showProfileAlert('New password must be at least 6 characters.', 'error');
                return;
            }
            if (newPassword && !currentPassword) {
                showProfileAlert('Enter your current password to change password.', 'error');
                return;
            }

            profileSaveBtn.disabled = true;
            profileSaveBtn.textContent = 'Saving...';

            try {
                const { res, data } = await apiRequest('/api/auth/update', {
                    method: 'POST',
                    body: JSON.stringify({
                        display_name: displayName,
                        email,
                        current_password: currentPassword,
                        new_password: newPassword
                    })
                });

                if (!res.ok || !data || !data.ok) {
                    showProfileAlert((data && data.error) || 'Could not update profile.', 'error');
                    return;
                }

                document.getElementById('editCurrentPassword').value = '';
                document.getElementById('editNewPassword').value = '';
                if (data.user) {
                    renderUser(data.user);
                }
                showProfileAlert('Profile updated.', 'success');
            } catch (err) {
                showProfileAlert('Could not reach the Drogon backend.', 'error');
            } finally {
                profileSaveBtn.disabled = false;
                profileSaveBtn.textContent = 'Save changes';
            }
        });
    }

    if (refreshProfileBtn) {
        refreshProfileBtn.addEventListener('click', async () => {
            clearProfileAlert();
            refreshProfileBtn.disabled = true;
            refreshProfileBtn.textContent = 'Refreshing...';
            try {
                await checkCurrentSession();
                showProfileAlert('User data synced.', 'success');
            } finally {
                refreshProfileBtn.disabled = false;
                refreshProfileBtn.textContent = 'Refresh';
            }
        });
    }

    logoutBtn.addEventListener('click', async () => {
        logoutBtn.disabled = true;
        try {
            await apiRequest('/api/auth/logout', { method: 'POST', body: '{}' });
        } catch (e) {
            // Even if network fails, return to login screen
        } finally {
            logoutBtn.disabled = false;
            showAuthForms();
            switchTab('login');
            showAlert('Signed out.', 'success');
        }
    });

    (async function init() {
        const online = await resolveApiBase();
        if (online) {
            await checkCurrentSession();
        }
    })();
})();
