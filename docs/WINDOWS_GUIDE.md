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

3. The temporary root password is **`ts&SK412`**. You'll type it into our installer in step 6.
4. Only use **Enable SSH**. Don't use Bavarian's **Install** or **Pair**. Those are for a different app.

SSH stays on until iDrive restarts, so install before you switch the car off. The Bavarian app shows your car's
VIN: cover it before you post a screenshot anywhere.

If the Bavarian app can't find the car, check the cable and the ignition and try again.

### 5. Find the car with our installer

Open **ID6 App Installer.exe**. If Windows asks whether it may use the network, choose **Allow**, including on
public networks.

Choose **Find car**. The installer fills in the addresses. **Head unit SSH IP** should be **169.254.199.119**.
If it shows **169.254.199.99**, change it to **169.254.199.119**.

![Find car fills in the addresses](screenshots/windows/win-3-find-car.png)

### 6. Fill in your car's details

1. **Root SSH password:** type **`ts&SK412`** (the Bavarian password from step 4).
2. **iDrive version:** type it exactly as iDrive shows it, for example `NBTevo_N18092I`. It ends in a
   **letter**: the last character is usually a capital **I** (as in India), not the number 1.
3. **iDrive display resolution:** most cars are **1280 × 480**. Wide screens, such as the 7 Series (G12) and the
   M6 (F13), are **1440 × 540**. Not sure? Pick 1280 × 480. The installer tells you if it's wrong.
4. Choose **Connect**.

![Password, iDrive version, screen size, then Connect](screenshots/windows/win-4-password.png)

### 7. Trust the car

A fingerprint appears. It identifies your head unit. Choose **Trust**.

![The fingerprint and the Trust button](screenshots/windows/win-5-trust.png)

### 8. Check compatibility

Choose **Check compatibility**. The installer reads your iDrive version and checks it before changing anything.
If it says your car isn't supported, stop there: nothing has been changed.

![Check compatibility and its result under Status](screenshots/windows/win-6-check.png)

### 9. Install the apps

Tick the apps you want, then choose **Install selected apps**. **Leave BM3 and MGFlasher alone** unless your car
really runs that tune. Every file is read back to check it. **Don't unplug the cable** while it works.

![Tick the apps, then Install selected apps](screenshots/windows/win-7-install.png)

### 10. Restart iDrive

When Status says **Installed and verified**, choose **Restart iDrive now**. The screen goes off and comes back
after about a minute. Navigation, phone and music stop until then. That's normal.

![Installed and verified, with Restart iDrive now](screenshots/windows/win-8-done.png)

### 11. Enjoy

Open the apps from **My Vehicle**. To update later, install the new version over the old one the same way.

The pictures of our installer show example details, not a real car.

## It didn't work

| What you see | What to do |
| --- | --- |
| *No 169.254.x.x network adapter found* | Check both ends of the cable and the ignition, and that the Ethernet adapter is on. Wait a minute after plugging in. |
| *The car did not reply*, or *no ENET gateway replied* | Check the cable and ignition, and allow the installer through the Windows firewall. Or type **169.254.199.119** as the **Head unit SSH IP** and choose **Connect**. The gateway box can stay empty. |
| *Enter the full NBTevo code shown on iDrive* | Type the iDrive version exactly, ending in a capital **I**. |
| SSH refused or timed out | SSH is off, usually because iDrive restarted. Do step 4 again. |
| *The chosen resolution differs from the active iDrive resolution* | Pick the size the message names, then choose **Check compatibility** again. |
| Anything else | Tick every box under **Diagnostics**, choose **Pull diagnostics**, and email the zip it saves on your Desktop to calgondd@gmail.com with your car model. |

More detail is in [Connecting your laptop to the car](CONNECT_AND_INSTALL.md).

## Changed your mind?

Connect the same way, then use **Uninstall selected apps** or **Uninstall everything**. A backup of anything
removed is kept on the car.

Install and test parked. You use this software at your own risk.
