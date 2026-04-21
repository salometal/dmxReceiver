// ============================================================
// VARIABILI DI STATO
// ============================================================
let currentIP = "0.0.0.0";
let currentUniverse = 0;
let currentRefresh = 25;

document.addEventListener('touchmove', function(e) {
    if (e.touches.length > 1) e.preventDefault();
}, { passive: false });

document.addEventListener('DOMContentLoaded', () => {
    updateStatus();
    setInterval(updateStatus, 3000);
    toggleIPFields();
    autoPopulateWifi();
    loadSetup();
});

// ============================================================
// STATUS
// ============================================================
function updateStatus() {
    fetch('/status')
        .then(r => r.text())
        .then(data => {
            const p = data.split("|");
            if (p.length < 6) return;

            const ssid           = p[0];
            currentIP            = p[1];
            currentUniverse      = p[2];
            currentRefresh       = p[3];
            const savedHostname  = p[4];
            const artnetConfirmed = p[5] === "1";
            const uptime         = p[6];

            // Badge WIFI
            document.getElementById("ssid-badge").innerText = "WIFI: " + ssid;

            // Badge stato segnale
            const modeBadge = document.getElementById("mode-badge");
            if (artnetConfirmed) {
                modeBadge.innerText = "🟢 LIVE";
                modeBadge.style.backgroundColor = "var(--success)";
                modeBadge.style.border = "";
            } else {
                modeBadge.innerText = "🟡 IN ASCOLTO";
                modeBadge.style.backgroundColor = "#ff9800";
                modeBadge.style.border = "";
            }

            // IP corrente
            const currentIpDisplay = document.getElementById("current-ip");
            if (currentIpDisplay) currentIpDisplay.innerText = currentIP;

            // Hostname input
            const hostInput = document.getElementById('hostname-input');
            if (hostInput && document.activeElement !== hostInput) {
                hostInput.value = savedHostname || "dmxreceiver";
                validateHostname(hostInput);
            }

            // Pannello sistema
            const valIp = document.getElementById("val-ip");
            if (valIp) valIp.innerText = currentIP;

            const valUniverse = document.getElementById("val-universe");
            if (valUniverse) valUniverse.innerText = currentUniverse;

            const valHz = document.getElementById("val-hz");
            if (valHz) valHz.innerText = currentRefresh + " Hz";

            const valUp = document.getElementById("val-up");
            if (valUp && uptime) valUp.innerText = formatUptime(parseInt(uptime));

         })
        .catch(e => console.error("Errore status:", e));
}

// ============================================================
// NAVIGAZIONE TAB
// ============================================================
function showTab(id) {
    document.querySelectorAll('.card').forEach(c => c.classList.remove('active'));
    document.querySelectorAll('nav button').forEach(b => b.classList.remove('active'));
    const target = document.getElementById(id);
    if (target) target.classList.add('active');
    const btnMap = { 'network': 'btn-network', 'pane-setup': 'btn-setup' };
    const btn = document.getElementById(btnMap[id]);
    if (btn) btn.classList.add('active');
}

function toggleHeader() {
    document.getElementById('main-header').classList.toggle('expanded');
}

// ============================================================
// NETWORK
// ============================================================
function autoPopulateWifi() {
    fetch('/wifi_list')
        .then(r => r.text())
        .then(data => {
            const dropdown = document.getElementById('wifi-dropdown');
            if (!dropdown || !data || data === "NONE") {
                if (dropdown) dropdown.innerHTML = '<option value="">Nessuna rete trovata</option>';
                return;
            }
            dropdown.innerHTML = '<option value="">-- Seleziona Rete --</option>';
            data.split(",").forEach(net => {
                const info = net.split("|");
                if (info[0]) {
                    const opt = document.createElement('option');
                    opt.value = info[0];
                    opt.text = info[0] + " (" + (info[1] || "??") + " dBm)";
                    dropdown.add(opt);
                }
            });
        })
        .catch(err => console.error("Errore WiFi:", err));
}

function selectNetwork(val) {
    if (val) document.getElementById('ssid-input').value = val;
}

function toggleIPFields() {
    const flag = document.getElementById('dhcp-flag');
    const fields = document.getElementById('static-fields');
    if (flag && fields) fields.style.display = flag.checked ? 'none' : 'block';
}

function handleForm(event, form) {
    event.preventDefault();
    const action = form.getAttribute("action");
    const params = new URLSearchParams(new FormData(form));
    const hInput = document.getElementById('hostname-input');
    if (hInput) params.set("h", hInput.value);

    if (action === "/connect") {
        const pwdField = document.getElementById("pwd");
        const pwdVal = pwdField ? pwdField.value.trim() : "";

        if (pwdVal === "") {
            const hVal = params.get("h") || "";
            fetch("/set-hostname?h=" + encodeURIComponent(hVal));
            alert("Configurazione completata. Riavvio in corso...\nRedirect tra 5 secondi a:\nhttp://" + hVal.toLowerCase() + ".local");
            setTimeout(() => { window.location.href = "http://" + hVal.toLowerCase() + ".local"; }, 5000);
        } else {
            if (!confirm("Il dispositivo si riavvierà. Procedere?")) return;
            params.set("s", document.getElementById("ssid-input").value);
            params.set("p", pwdVal);
            params.set("h", hInput ? hInput.value : "");
            fetch(action + "?" + params.toString()).then(r => r.text()).then(msg => {
                alert(msg);
                location.reload();
            });
        }
    }
}

function validateHostname(input) {
    input.value = input.value.toLowerCase().replace(/[^a-z0-9-]/g, '');
    const preview = document.getElementById('hostname-preview');
    const name = input.value || "dmxreceiver";
    preview.innerText = `http://${name}.local`;
}

// ============================================================
// SETUP
// ============================================================
function saveSetup() {
    const universe = document.getElementById('setup-universe').value;
    const refresh  = document.getElementById('setup-refresh').value;
    const ledmode  = document.getElementById('setup-led').value;

    fetch(`/save_setup?universe=${universe}&refresh=${refresh}&ledmode=${ledmode}`)
        .then(r => r.text())
        .then(res => {
            if (res === "OK") alert("Impostazioni salvate.");
        })
        .catch(err => console.error("Errore saveSetup:", err));
}

function loadSetup() {
    fetch('/get_setup')
        .then(r => r.text())
        .then(data => {
            const p = data.split("|");
            if (p.length >= 3) {
                document.getElementById('setup-universe').value = p[0];
                document.getElementById('setup-refresh').value  = p[1];
                document.getElementById('setup-led').value      = p[2];
            }
        })
        .catch(err => console.error("Errore loadSetup:", err));
}

// ============================================================
// UTILITY
// ============================================================
function identify() {
    fetch('/identify');
}

function formatUptime(seconds) {
    const h = Math.floor(seconds / 3600);
    const m = Math.floor((seconds % 3600) / 60);
    const s = seconds % 60;
    return [h, m, s].map(v => String(v).padStart(2, '0')).join(':');
}