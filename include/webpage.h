const char WEBPAGE_HTML[] = R"rawliteral(
<!DOCTYPE html>
<html>
  <head>
    <meta charset="UTF-8" />
    <meta name="viewport" content="width=device-width, initial-scale=1.0" />
    <title>HP Gen8 Fan Control</title>
    <style>
      * {
        box-sizing: border-box;
      }
      body {
        font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto,
          sans-serif;
        background: linear-gradient(135deg, #1a1a2e 0%, #16213e 100%);
        color: #fff;
        min-height: 100vh;
        margin: 0;
        padding: 20px;
      }
      .container {
        max-width: 400px;
        margin: 0 auto;
      }
      h1 {
        text-align: center;
        font-size: 1.5em;
        margin-bottom: 30px;
        color: #00d4ff;
      }
      .card {
        background: rgba(255, 255, 255, 0.1);
        border-radius: 15px;
        padding: 20px;
        margin-bottom: 20px;
        backdrop-filter: blur(10px);
      }
      .status-row {
        display: flex;
        justify-content: space-between;
        padding: 10px 0;
        border-bottom: 1px solid rgba(255, 255, 255, 0.1);
      }
      .status-row:last-child {
        border-bottom: none;
      }
      .label {
        color: #aaa;
      }
      .value {
        font-weight: bold;
        font-size: 1.2em;
      }
      .value.hp {
        color: #ff6b6b;
      }
      .value.fan {
        color: #4ecdc4;
      }

      .checkbox-container {
        display: flex;
        align-items: center;
        gap: 15px;
        padding: 15px 0;
      }
      .checkbox-container input[type="checkbox"] {
        width: 24px;
        height: 24px;
        cursor: pointer;
      }
      .checkbox-label {
        font-size: 1.1em;
      }

      .slider-container {
        padding: 15px 0;
      }
      .slider-label {
        display: flex;
        justify-content: space-between;
        margin-bottom: 10px;
      }
      input[type="range"] {
        width: 100%;
        height: 8px;
        border-radius: 4px;
        background: #333;
        outline: none;
        -webkit-appearance: none;
      }
      input[type="range"]::-webkit-slider-thumb {
        -webkit-appearance: none;
        width: 24px;
        height: 24px;
        border-radius: 50%;
        background: #00d4ff;
        cursor: pointer;
      }

      .btn {
        width: 100%;
        padding: 15px;
        border: none;
        border-radius: 10px;
        font-size: 1.1em;
        font-weight: bold;
        cursor: pointer;
        margin-top: 10px;
        transition: transform 0.1s;
      }
      .btn:active {
        transform: scale(0.98);
      }
      .btn-save {
        background: linear-gradient(135deg, #00d4ff, #0099cc);
        color: #000;
      }

      .threshold-note {
        text-align: center;
        font-size: 0.85em;
        color: #888;
        margin-top: 20px;
      }
    </style>
  </head>
  <body>
    <div class="container">
      <h1>HP Gen8 Fan Control</h1>

      <div class="card">
        <div class="status-row">
          <span class="label">HP inverted:</span>
          <span class="value hp" id="hpRaw">--</span>
          <span class="label">valid:</span>
          <span class="value hp" id="hpValid">--</span>
        </div>
        <div class="status-row">
          <span class="label">Fan current:</span>
          <span class="value fan" id="fanPwm">--</span>
        </div>
      </div>

      <div class="card">
        <div class="checkbox-container">
          <input type="checkbox" id="override" onchange="updateSliderState()" />
          <span class="checkbox-label">Enable override</span>
        </div>

        <div class="slider-container">
          <div class="slider-label">
            <span>Fan speed:</span>
            <span id="sliderValue">30%</span>
          </div>
          <input
            type="range"
            id="fanSpeed"
            min="0"
            max="100"
            value="30"
            oninput="document.getElementById('sliderValue').textContent = this.value + '%'"
          />
        </div>

        <button class="btn btn-save" onclick="saveSettings()">Save</button>
      </div>

      <p class="threshold-note">
        Warning: If HP > {{HP_THRESHOLD}}%, override automatically disables
      </p>
    </div>

    <script>
      function updateSliderState() {
        document.getElementById("fanSpeed").disabled =
          !document.getElementById("override").checked;
      }

      function loadStatus() {
        fetch("/status")
          .then((r) => r.json())
          .then((data) => {
            document.getElementById("hpRaw").textContent = data.hpRaw + "%";
            document.getElementById("hpValid").textContent = data.hpValid + "%";
            document.getElementById("fanPwm").textContent = data.fanPwm + "%";
          });
      }

      function loadInitial() {
        fetch("/status")
          .then((r) => r.json())
          .then((data) => {
            document.getElementById("hpRaw").textContent = data.hpRaw + "%";
            document.getElementById("fanPwm").textContent = data.fanPwm + "%";
            document.getElementById("override").checked = data.override;
            document.getElementById("fanSpeed").value = data.fanSpeed;
            document.getElementById("sliderValue").textContent =
              data.fanSpeed + "%";
            updateSliderState();
          });
      }

      function saveSettings() {
        const override = document.getElementById("override").checked;
        const fanSpeed = document.getElementById("fanSpeed").value;

        fetch(
          "/save?override=" + (override ? "1" : "0") + "&fanSpeed=" + fanSpeed
        )
          .then((r) => r.text())
          .then(() => {
            alert("Saved!");
            loadStatus();
          });
      }

      // Initial load + auto-refresh
      loadInitial();
      setInterval(loadStatus, 10000);
    </script>
  </body>
</html>

)rawliteral";