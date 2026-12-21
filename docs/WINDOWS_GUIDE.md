# How to install the apps with a Windows laptop

Step by step, with pictures. It takes about 15 minutes once you have the parts. No laptop? Use the
[phone guide](PHONE_GUIDE.md) instead.

## What you need

- **A Windows laptop:** Windows 10 or 11, 64-bit.
- **A BMW ENET cable:** OBD plug on one end, Ethernet plug on the other. It must be an **ENET** cable, not a
  K+DCAN (USB) cable or a Bluetooth OBD dongle.
- **A USB Ethernet adapter**, only if your laptop has no Ethernet port.
- **Internet on the laptop** (Wi-Fi is fine) while you're at the car. The Bavarian app needs it to turn SSH on.
- **iDrive ID6 (NBT Evo)** on a version the installer supports. It checks before it changes anything.
- **A battery charger (recommended).** The ignition stays on the whole time.

## Part 1: At home

### 1. Get our installer

Download `ID6-App-Installer-Windows-x64.zip` from the [Releases](../../../releases) page and unzip it to a
folder. Inside is **ID6 App Installer.exe**.

### 2. Get the Bavarian SSH app

Bavarian's app turns on SSH on the head unit for a while, so our installer can copy the apps over. It isn't
made by us.

1. Open **[ssh.bavarian-aa.uk](https://ssh.bavarian-aa.uk/)** and download the **Windows** version
   (`bavarian-ssh-client-windows.zip`). Unzip it.
2. When you open it, Windows may warn that it doesn't know the app. Choose **More info**, then **Run anyway**.

## Part 2: In the car

### 3. Plug in

1. Park somewhere safe, with the handbrake on.
2. Switch the **ignition on** (press Start without your foot on the brake), or start the engine if you have no
   charger. Let iDrive start fully.
3. Plug the ENET cable into the **OBD port** (under the dashboard on the driver's side, near your knees), then
   into the laptop.
4. Wait about a minute. Windows may call the cable connection "Unidentified network". That's normal. Keep Wi-Fi
   on for the internet.

### 4. Turn SSH on with the Bavarian app

1. Open the Bavarian app. Leave **Car IP** empty and choose **Enable SSH**.

   ![The Bavarian app: leave Car IP empty and choose Enable SSH](screenshots/windows/win-1-bavarian-start.png)

2. Wait until the last line says **SSH: enabled**.

   ![The Bavarian app says SSH: enabled](screenshots/windows/win-2-bavarian-enabled.png)

3. Only use **Enable SSH**. Don't use Bavarian's **Install** or **Pair**. Those are for a different app.

SSH stays on until iDrive restarts, so install before you switch the car off. The Bavarian app shows your car's
VIN: cover it before you post a screenshot anywhere.

If the Bavarian app can't find the car, check the cable and the ignition and try again.

### 5. Find the car with our installer

Open **ID6 App Installer.exe**. If Windows asks whether it may use the network, choose **Allow**, including on
public networks.

Choose **Find car**. The rest happens by itself: the installer finds your car, reads its iDrive version and screen
size, and checks that the apps fit. Nothing is changed yet. If your car isn't supported, it says so and stops.

![The first page, with the Find car button](screenshots/windows/win-3-find-car.png)

### 6. Choose your apps

Choose **Add** next to the apps you want. **Leave the apps under "Only for some cars" alone** unless your car really
has what the line under the name says.

![Add the apps you want](screenshots/windows/win-4-choose-apps.png)

### 7. Install

Choose **Install** and wait. It takes about a minute. **Don't unplug the cable** and leave the car on.

![Installing](screenshots/windows/win-5-install.png)

### 8. Restart iDrive

When it says **All done**, choose **Restart iDrive now**. The screen goes off and comes back after about a minute.
Navigation, phone and music stop until then. That's normal.

![All done, with Restart iDrive now](screenshots/windows/win-6-done.png)

### 9. Enjoy

Open the apps from **My Vehicle**, then unplug the cable. To update later, install the new version over the old one the same way.

The pictures of our installer show example details, not a real car.

## It didn't work

If something goes wrong, the installer says what happened, why, and what to do. The most common ones:

| What you see | What to do |
| --- | --- |
| **No cable or car Wi-Fi found** | Check both ends of the cable and the ignition, and that the Ethernet adapter is on. Wait a minute after plugging in. |
| **The car isn't answering** | Check the cable and ignition, turn off any VPN, and allow the installer through the Windows firewall. |
| **Your car is still locked** | The car locks itself again when iDrive restarts or the car is switched off. Do step 4 again. |
| **The car didn't accept the password** | Another tool unlocked your car. Open **For experts** on the first page and type that tool's password. |
| **Couldn't tell your screen size** | Open **For experts**, pick your screen size and choose **Check car**. Most cars are 1280 × 480. Wide screens, such as the 7 Series (G12) and the M6 (F13), are 1440 × 540. |
| Anything else | Choose **Get diagnostics**. It saves one zip on your Desktop and shows where to email it: calgondd@gmail.com. Say what went wrong, and your car's model and year. |

More detail is in [Connecting your laptop to the car](CONNECT_AND_INSTALL.md).

## Changed your mind?

Connect the same way, then choose **Remove** next to an app, or **Remove all apps**. A backup of anything
removed is kept on the car.

Install and test parked. You use this software at your own risk.
