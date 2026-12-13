
# 🚀 Mission Spatiale 2D - Simulateur d'Atterrissage (ESP32 & Raspberry Pi)

Ce projet est un simulateur d'atterrissage spatial en 2D. Il permet à un pilote de poser une navette sur une cible au sol en utilisant une commande physique (MPU6050) et un tableau de bord (LCD & Matrice LED). Le système communique sans fil via **BLE (Bluetooth Low Energy)** entre un ESP32 (contrôle de vol) et un Raspberry Pi (station au sol / GUI).

##  Architecture du Système

Le projet repose sur deux modules programmables communicants :
1. **ESP32 (Flight Controller)** : Gère la physique en temps réel (gravité, poussée, carburant), les capteurs (I2C) et l'affichage physique (LCD, Matrice).
2. **Raspberry Pi (Ground Station)** : Héberge le serveur web (Flask), l'interface graphique (GUI), la base de données (SQLite) et communique avec l'ESP32 via BLE.

```text
[ MPU6050 (I2C) ] <---> [ ESP32 ] <---( BLE )---> [ Raspberry Pi ] <---( WebSockets )---> [ GUI Web ]
[ LCD (I2C) ]           [ 74HC595 ]                 [ Serveur Flask ]
[ Bouton / Buzzer ]     [ Matrice 8x8 ]              [ SQLite DB ]
```

##  Composants Matériels et Protocoles

*   **MPU6050 (Nouveau composant 1)** : Mesure l'angle de roulis (*roll*) pour orienter la poussée. (Communication : **I2C**)
*   **Matrice LED 8x8 avec 2x 74HC595 (Nouveau composant 2)** : Mini-radar temps réel et indicateur de succès/échec. (Communication : **Série synchrone / SPI**)
*   **Écran LCD 16x2** : Affichage des données de vol (Altitude, Vitesse, Carburant). (Communication : **I2C**)
*   **Bouton poussoir & Buzzer** : Commande des propulseurs et alerte sonore (avec diode de roue libre 1N4148 pour protection FCEM).
*   **Interrupteur à glissière** : Coupure physique du buzzer.

##  Paramètres Configurables (Cahier des charges)

L'interface Web permet de configurer les paramètres suivants avant chaque lancement (avec des valeurs par défaut) :
*   L'accélération gravitationnelle (`Gravité`)
*   Vitesses maximales d'ascension, de descente et latérale (`Vit. Ascension/Descente/Latérale Max`)
*   La quantité de carburant (`Carburant`)
*   La hauteur au départ (`Hauteur`)
*   Vitesse seuil à l'atterrissage (`Vit. Atterrissage`)

##  Fonctionnement et Machine à États

Le système utilise une machine à états finis : `IDLE` → `FLYING` → `SUCCESS` / `FAILURE`.

1.  **Démarrage** : L'utilisateur configure et clique sur "DÉMARRER". Le Pi envoie la commande `START,g,asc,desc,hor,fuel,alt,land` via BLE GATT Write.
2.  **Boucle de vol** : L'ESP32 met à jour la physique à 50Hz, lit le MPU6050 et envoie la télémétrie (CSV) au Pi toutes les 200ms via BLE Notify.
3.  **Fin de mission** : 
    *   **Succès** : Atterrissage en douceur (sous le seuil de vitesse). Score calculé par rapport à la cible.
    *   **Échec** : Vitesse excessive ou sortie des limites de l'écran.
    *   **Abandon** : Bouton d'arrêt d'urgence sur l'interface Web.

---

##  Guide d'Installation et d'Utilisation

### 1. Préparation de l'ESP32
1. Ouvrez `esp32_ble_lander.ino` dans l'IDE Arduino.
2. Sélectionnez la carte **ESP32 Dev Module**.
3. Installez les bibliothèques requises : `LiquidCrystal_I2C`, `ESP32 BLE Arduino` (incluse dans le core ESP32).
4. Téléversez le code.

### 2. Préparation du Raspberry Pi
Ouvrez un terminal sur le Raspberry Pi et clonez ce dépôt.

```bash
# Installer les dépendances Python
pip3 install bleak flask flask-socketio eventlet
```
*(Si vous rencontrez l'erreur `externally-managed-environment`, utilisez `pip3 install ... --break-system-packages`)*

### 3. Lancement du Système
1. **Allumez l'ESP32**. Il diffusera en BLE sous le nom `ESP32_Lander`.
2. Sur le Raspberry Pi, dans le dossier du projet, lancez le serveur :
```bash
python3 app.py
```
3. Ouvrez un navigateur web sur le Raspberry Pi (ou un autre appareil sur le même réseau) et accédez à l'adresse IP du Pi sur le port 5000 :
```text
http://<IP_DU_RASPBERRY>:5000
http://127.0.0.1:5000/
```

## Structure du Dépôt

```text
/
├── esp32_code/
│   └── esp32.ino   # Code principal pour le module de vol
├── raspberry_pi/
│   ├── app.py                 # Serveur Flask & Passerelle BLE
│   ├── history.db             # Base de données SQLite (générée auto)
│   └── templates/
│       └── index.html         # Interface Graphique Web (Chart.js & SocketIO)
└── README.md                  # Ce fichier
```
### Schéma

![schématisation](schema.png)

##  Auteur
*   **[Zhang / Zhang]**
*   Cours : 420-555 Programmation appliquée aux objets connectés
*   Session : Automne 2026

---
*Note : Ce projet démontre l'intégration de composants actifs/passifs, de protocoles de communication hétérogènes (I2C, SPI, BLE) et d'une interface utilisateur complète pour la gestion d'un système embarqué temps réel.*
```
