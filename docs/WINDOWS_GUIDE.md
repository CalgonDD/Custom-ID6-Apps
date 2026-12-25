# How to install the apps with a Windows laptop

Do one step at a time, from top to bottom. Every step has a picture. The **red box** shows what to press.

It takes about 15 minutes. No laptop? Use the [phone guide](PHONE_GUIDE.md).

## What you need

| | |
| --- | --- |
| <img src="../source/web/looks/how-plug-1.jpg" alt="An ENET cable" width="260"> | **A BMW ENET cable.** One end fits the car. The other end looks like a home internet plug. Bluetooth plugs and USB (K+DCAN) cables **don't work**. |

- **A laptop** with Windows 10 or 11 (64-bit).
- **A USB Ethernet adapter**, but only if your laptop has no internet socket for the cable.
- **Internet on the laptop** while you sit in the car. Wi-Fi from your phone is fine.
- **A BMW with iDrive ID6 (NBT Evo).** Not sure? The installer checks it for you before it changes anything.
- **A car battery charger** is a good idea, because the car stays switched on.

# Part 1: At home

## Step 1. Download our installer

Open the [Releases page](../../../releases/latest). Scroll down to **Assets**. Click **ID6-App-Installer-Windows-x64.zip**.

<img src="screenshots/windows/win-download.png" alt="Click ID6-App-Installer-Windows-x64.zip under Assets" width="600">

## Step 2. Unzip it

Open your **Downloads** folder. Right-click the file, click **Extract All...**, then click **Extract**.

<img src="screenshots/windows/win-unzip.png" alt="Right-click the zip file and click Extract All" width="760">

## Step 3. Download the Bavarian app

This free app unlocks the car so our installer can get in. It isn't made by us.

Open **[ssh.bavarian-aa.uk](https://ssh.bavarian-aa.uk/)**. Scroll down to **Windows** and click **Download**. Then unzip it, the same way as in step 2.

<img src="screenshots/windows/win-bavarian-download.png" alt="Click Download next to Windows" width="600">

## Step 4. Check that both apps open

Double-click the Bavarian app, then **ID6 App Installer.exe**.

<img src="screenshots/windows/win-open.png" alt="Double-click ID6 App Installer.exe" width="600">

Does a blue box say **Windows protected your PC**? Click **More info**, then **Run anyway**.

<img src="screenshots/windows/win-smartscreen.png" alt="Click More info, then Run anyway" width="760">

Does Windows ask about your **networks**? Click **Allow**.

<img src="screenshots/windows/win-firewall.png" alt="Click Allow" width="560">

The installer shows its **Terms of Use** the first time you open each new version. Read them, then click **I agree**.

<img src="screenshots/windows/win-risk.png" alt="Click I agree under the Terms of Use" width="760">

It opens in your PC's language. Want another one? Pick it at the top right.

Both open? You're ready to go to the car.

# Part 2: In the car

## Step 5. Switch the car on

Park somewhere safe and put the handbrake on. Press the **Start** button **without touching the brake**. Wait until the iDrive screen is fully on.

<img src="../source/web/looks/how-plug-3.jpg" alt="Press Start without touching the brake" width="420">

## Step 6. Plug the cable in

The socket is under the dashboard on the driver's side, near your knees. Plug the cable in there. Plug the other end into your laptop.

<img src="../source/web/looks/how-plug-2.jpg" alt="The socket is under the dashboard on the driver side" width="420">

Now wait **one minute**. Leave Wi-Fi on. Windows may say "Unidentified network" or "No internet" for the cable. That's normal.

## Step 7. Unlock the car

Open the **Bavarian app**. Don't type anything. Click **Enable SSH**.

<img src="screenshots/windows/win-1-bavarian-start.png" alt="Click Enable SSH" width="600">

Wait until the last line says **SSH: enabled**.

<img src="screenshots/windows/win-2-bavarian-enabled.png" alt="The last line says SSH: enabled" width="600">

**Don't switch the car off now.** That locks it again, and you'd have to repeat this step.

If you see **Install** or **Pair** in the Bavarian app, leave them alone. They're for a different app.

## Step 8. Find the car

Open **ID6 App Installer.exe** and click **Find car**.

<img src="screenshots/windows/win-find-car.png" alt="Click Find car" width="760">

Wait. The installer finds your car by itself.

<img src="screenshots/windows/win-finding.png" alt="Looking for your car" width="760">

When the top left says **Connected**, it worked. Nothing has been changed on your car yet.

<img src="screenshots/windows/win-found.png" alt="The top left says Connected" width="760">

## Step 9. Choose how the apps look

You can skip this step. The apps then get their normal look.

Click **Choose look**.

<img src="screenshots/windows/win-same-look.png" alt="Click Choose look next to Same look for all apps" width="760">

Scroll down to see all the looks. Click the one you like, then click the blue button.

<img src="screenshots/windows/win-look-picked.png" alt="Click a look, then the blue button" width="760">

The **M look for apps** switch is off to start with: on the car the apps have no M logo and plain names, like Temps. Want M logos? Switch it on. The apps then get the M logo, and Temps is called MTemps.

<img src="screenshots/windows/win-m-branding-off.png" alt="The M switch, off to start with" width="760">

Want the apps on the car's screen in your language? Pick it under **Language for the apps**. The installer downloads it, so you need internet for this. You can choose English, Bulgarian, Chinese (Simplified), Croatian, Czech, Danish, Dutch, Estonian, Finnish, French, German, Greek, Hungarian, Italian, Japanese, Latvian, Lithuanian, Norwegian, Polish, Portuguese, Romanian, Russian, Serbian, Slovak, Slovenian, Spanish, Swedish, Turkish and Ukrainian.

<img src="screenshots/windows/win-language.png" alt="The language list for the apps" width="760">

## Step 10. Choose your apps

Click **Add** next to every app you want.

<img src="screenshots/windows/win-add.png" alt="Click Add next to the apps you want" width="760">

**Careful:** the apps under **Only for some cars** only work if your car has what the orange text says. Not sure? Don't add them. **xDrive** is only for F-series cars with xDrive, and **DPF** only for diesels.

<img src="screenshots/windows/win-some-cars.png" alt="The apps under Only for some cars" width="760">

Want a different look for one app? Click **Look** under its name.

<img src="screenshots/windows/win-one-look.png" alt="Choosing a look for one app" width="760">

## Step 11. Install

Check that your apps say **Added**, then click **Install**.

<img src="screenshots/windows/win-added.png" alt="Click Install" width="760">

**Shift** asks how far its rev dial should go. Pick the one nearest your engine's red line, then click the blue button.

<img src="screenshots/windows/win-mshift.png" alt="Shift asks for its rev range" width="760">

**Strobe** asks which car picture you want. Choose one, then click the blue button.

<img src="screenshots/windows/win-mstrobe.png" alt="Strobe asks for a car picture" width="760">

**BM3** and **MGFlasher** ask you to confirm that your car has that tune. Tick the box only if it does. For **BM3** you can also type your own names for your four maps.

<img src="screenshots/windows/win-tune.png" alt="Tick the box only if your car has that tune" width="760">

Now wait about a minute. **Don't unplug the cable and don't switch the car off.**

<img src="screenshots/windows/win-installing.png" alt="Installing" width="760">

## Step 12. Restart iDrive

It says **All done**. Click **Restart iDrive now**.

<img src="screenshots/windows/win-done.png" alt="Click Restart iDrive now" width="760">

Click **Yes, restart**.

<img src="screenshots/windows/win-restart-yes.png" alt="Click Yes, restart" width="760">

The car's screen goes dark and comes back after about a minute. **That's normal.** Music, phone and navigation stop until then.

<img src="screenshots/windows/win-restarted.png" alt="iDrive is restarting" width="760">

## Step 13. Open your apps

On the car's screen, open **My Vehicle**. Your apps are in the list.

<img src="screenshots/idrive-my-vehicle.jpg" alt="My Vehicle on the iDrive screen, with the apps in the list" width="640">

Unplug the cable. **You're finished.**

# Something went wrong?

The installer tells you what happened and what to do. Do what the box says, then click the blue button.

<img src="screenshots/windows/win-locked.png" alt="A box that says what is wrong and what to do" width="760">

| What it says | What to do |
| --- | --- |
| **No cable or car Wi-Fi found** | Push both ends of the cable in firmly. Check that the car is switched on. Wait a minute and try again. |
| **The car isn't answering** | Check the cable and that the car is switched on. Turn off any VPN. If Windows asks about networks, click **Allow**. |
| **Your car is still locked** | Do step 7 again, then click **Try again**. The car locks itself every time it's switched off or iDrive restarts. |
| **The car didn't accept the password** | Someone unlocked your car with another tool. Click **For experts** on the first page and type that tool's password in **Root SSH password**. |
| **Couldn't tell your screen size** | Click **For experts**, choose your screen size and click **Check car**. Most cars are 1280 × 480. Wide screens, such as the 7 Series (G12) and the M6 (F13), are 1440 × 540. |
| **Your iDrive version isn't supported yet** | The apps don't work on your car yet. Nothing was changed. Send us diagnostics (below) if you want it supported. |

This is where **For experts** is. The red boxes show the password and the screen size.

<img src="screenshots/windows/win-experts.png" alt="The password and the screen size under For experts" width="760">

**The Bavarian app can't find the car?** Check the cable and that the car is switched on, wait a minute, then click **Enable SSH** again.

## Still stuck? Send us diagnostics

Keep the cable plugged in. Click **Get diagnostics** on the left.

<img src="screenshots/windows/win-diagnostics.png" alt="Click Get diagnostics on the left" width="760">

Click the blue **Get diagnostics** button and wait.

<img src="screenshots/windows/win-diagnostics-box.png" alt="Click the blue Get diagnostics button" width="760">

A zip file is now on your Desktop. Click **Send Mail**. Your email app opens with the address filled in, and a window shows you the file. Drag the file into the email. Write what went wrong, and your car's model and year, then send it.

No email app on your PC? Send the zip file to **calgondd@gmail.com** yourself.

<img src="screenshots/windows/win-diagnostics-send.png" alt="Click Send Mail" width="760">

The Bavarian app shows your car's VIN. Cover it before you post a picture of it anywhere.

# Later: update or remove apps

First do steps 5 to 8 again.

**Update everything:** click **Update all**, then click **Install**. Each app shows the look it will get. Click **Look** under its name to change it.

<img src="screenshots/windows/win-update-all.png" alt="Click Update all, then Install" width="760">

**Update or remove one app:** click **Update** or **Remove** next to it, then click **Install** at the bottom.

<img src="screenshots/windows/win-on-your-car.png" alt="Click Update or Remove next to an app" width="760">

**Remove everything:** click **Remove all apps** on the left.

<img src="screenshots/windows/win-remove-all.png" alt="Click Remove all apps on the left" width="760">

Click **Yes, remove all**. You can add the apps again at any time.

<img src="screenshots/windows/win-remove-all-yes.png" alt="Click Yes, remove all" width="760">

**See if there are newer apps:** click **Check for updates** at the top. You need internet for this.

<img src="screenshots/windows/win-updates.png" alt="Click Check for updates at the top" width="760">

**A newer installer?** It is offered first. Click **Update installer**. It downloads, checks and reopens itself.

<img src="screenshots/windows/win-update-installer.png" alt="Click Update installer" width="760">

Installers up to v2.1.0 can't do this. Download the new one from the [Releases page](../../../releases/latest) once.

---

The pictures show an example, not a real car. Some boxes from Windows are drawings, so yours can look a little different. More detail: [Connecting your laptop to the car](CONNECT_AND_INSTALL.md).

Only do this while parked. You use this software at your own risk.
