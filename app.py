
import asyncio
import threading
from bleak import BleakClient, BleakScanner
from flask import Flask, render_template, jsonify, request
from flask_socketio import SocketIO
import sqlite3

# ================= Configuration BLE =================
SERVICE_UUID = "4fafc201-1fb5-459e-8fcc-c5c9c331914b"
TELEMETRY_UUID = "beb5483e-36e1-4688-b7f5-ea07361b26a8"
COMMAND_UUID = "a1b2c3d4-e5f6-7890-1234-56789abcdef0"

app = Flask(__name__)
app.config['SECRET_KEY'] = 'secret!'

socketio = SocketIO(
    app,
    cors_allowed_origins="*",
    async_mode='threading'
)

# ================= Initialisation de la base de donnees =================
def init_db():
    conn = sqlite3.connect('history.db')
    c = conn.cursor()

    c.execute('''CREATE TABLE IF NOT EXISTS missions
                 (id INTEGER PRIMARY KEY AUTOINCREMENT,
                  time TIMESTAMP DEFAULT CURRENT_TIMESTAMP,
                  result TEXT, score REAL)''')

    conn.commit()
    conn.close()


# ================= Variables BLE =================
ble_client = None
ble_loop = asyncio.new_event_loop()
is_connected = False

last_game_state = 0  # Eviter l'enregistrement des resultats en double


# ================= Reception des donnees de telemetrie =================
def notification_handler(sender, data):
    global last_game_state

    try:
        msg = data.decode('utf-8')
        parts = msg.split(',')

        if len(parts) == 7:
            current_state = int(parts[0])

            telemetry = {
                'state': current_state,
                'alt': float(parts[1]),
                'vx': float(parts[2]),
                'vy': float(parts[3]),
                'fuel': float(parts[4]),
                'posX': float(parts[5]),
                'targetX': float(parts[6])
            }

            socketio.emit('telemetry', telemetry)

            # Verifier si la mission est terminee
            if current_state in [2, 3]:

                # Eviter d'enregistrer plusieurs fois le meme resultat
                if last_game_state not in [2, 3]:

                    result_str = "REUSSITE" if current_state == 2 else "ECHEC"

                    score = (
                        abs(telemetry['posX'] - telemetry['targetX'])
                        if current_state == 2 else 0
                    )

                    conn = sqlite3.connect('history.db')
                    c = conn.cursor()

                    c.execute(
                        "INSERT INTO missions (result, score) VALUES (?, ?)",
                        (result_str, round(score, 2))
                    )

                    conn.commit()
                    conn.close()

                    print(
                        f"Mission enregistree : {result_str}, "
                        f"score : {round(score, 2)}"
                    )

                    socketio.emit(
                        'mission_ended',
                        {
                            'result': result_str,
                            'score': round(score, 2)
                        }
                    )

            # Mettre a jour le dernier etat du jeu
            last_game_state = current_state

    except Exception as e:
        print("Erreur lors de l'analyse des donnees :", e)


# ================= Tache de connexion BLE =================
async def ble_task():
    global ble_client, is_connected

    while True:
        try:
            print("Recherche de l'appareil ESP32_Lander...")

            device = await BleakScanner.find_device_by_name(
                "ESP32_Lander",
                timeout=10.0
            )

            if device is None:
                await asyncio.sleep(3)
                continue

            print(
                f"Appareil trouve : {device.address}. "
                "Connexion en cours..."
            )

            async with BleakClient(device.address) as client:

                ble_client = client
                is_connected = True

                print("Connexion reussie ! Reception des donnees en cours.")

                await client.start_notify(
                    TELEMETRY_UUID,
                    notification_handler
                )

                while client.is_connected:
                    await asyncio.sleep(1)

                is_connected = False
                print("Connexion BLE interrompue.")

        except Exception as e:
            print(f"Erreur BLE : {e}")

            is_connected = False
            ble_client = None

            await asyncio.sleep(3)


# ================= Execution de la boucle BLE =================
def run_ble_loop():
    asyncio.set_event_loop(ble_loop)
    ble_loop.run_until_complete(ble_task())


# ================= Page principale =================
@app.route('/')
def index():
    return render_template('index.html')


# ================= Historique des missions =================
@app.route('/api/history')
def history():
    conn = sqlite3.connect('history.db')
    c = conn.cursor()

    c.execute(
        "SELECT time, result, score FROM missions ORDER BY id DESC LIMIT 10"
    )

    rows = c.fetchall()
    conn.close()

    return jsonify(rows)


# ================= Demarrer une mission =================
@app.route('/api/start', methods=['POST'])
def start():
    global last_game_state

    if is_connected and ble_client:

        last_game_state = 1  # Reinitialiser le verrou anti-doublon

        data = request.json

        g = data.get('gravity', 1.0)
        max_asc = data.get('maxAscent', 5.0)
        max_desc = data.get('maxDescent', 5.0)
        max_hor = data.get('maxHorizontal', 5.0)
        fuel = data.get('fuel', 100.0)
        alt = data.get('altitude', 30.0)
        max_land = data.get('maxSpeed', 3.0)

        cmd = (
            f"START,{g},{max_asc},{max_desc},"
            f"{max_hor},{fuel},{alt},{max_land}"
        ).encode('utf-8')

        asyncio.run_coroutine_threadsafe(
            ble_client.write_gatt_char(COMMAND_UUID, cmd),
            ble_loop
        )

        return jsonify({"status": "started"})

    return jsonify({"error": "Non connecte"}), 400


# ================= Annuler une mission =================
@app.route('/api/abort', methods=['POST'])
def abort():
    if is_connected and ble_client:

        asyncio.run_coroutine_threadsafe(
            ble_client.write_gatt_char(COMMAND_UUID, b"ABORT"),
            ble_loop
        )

        return jsonify({"status": "aborted"})

    return jsonify({"error": "Non connecte"}), 400


# ================= Demarrage de l'application =================
if __name__ == '__main__':

    init_db()

    threading.Thread(
        target=run_ble_loop,
        daemon=True
    ).start()

    socketio.run(
        app,
        host='0.0.0.0',
        port=5000
    )
