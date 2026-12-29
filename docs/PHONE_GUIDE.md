# How to install the apps with an Android phone

Do one step at a time, from top to bottom. Every step has a picture. The **red box** shows what to tap.

You don't need a laptop. Have one? The [Windows guide](WINDOWS_GUIDE.md) works too.

## What you need

| | |
| --- | --- |
| <img src="../source/web/looks/how-plug-1.jpg" alt="An ENET cable" width="260"> | **A BMW ENET cable.** One end fits the car. The other end looks like a home internet plug. Bluetooth plugs and USB (K+DCAN) cables **don't work**. |

- **An Android phone** with Android 10 or newer and a USB-C socket. iPhones don't work.
- **The phone must be 64-bit (arm64-v8a).** The app won't install on 32-bit phones (armeabi-v7a), such as some Galaxy A13 phones.
- **A USB-C to Ethernet adapter.** It joins the cable to your phone.
- **A full phone battery.** The adapter usually takes the charging socket.
- **Mobile data or Wi-Fi** while you sit in the car.
- **A BMW with iDrive ID6 (NBT Evo).** Not sure? The app checks it for you before it changes anything.

Have a Wi-Fi ENET adapter instead of a cable? Read [Using a Wi-Fi adapter](#using-a-wi-fi-adapter) first.

# Part 1: At home

The apps aren't in the Google Play Store, so you download them yourself.

## Step 1. Download the Bavarian app

This free app unlocks the car so our app can get in. It isn't made by us.

On your phone, open **[ssh.bavarian-aa.uk](https://ssh.bavarian-aa.uk/)**. Scroll down to **Android** and tap **Download**.

<img src="screenshots/phone/app-bavarian-download.png" alt="Tap Download next to Android" width="560">

## Step 2. Install it

Open the downloaded file. Does your phone say it can't install unknown apps? Tap **Settings** and switch on **Allow from this source**. Then go back.

<img src="screenshots/phone/app-allow-browser.png" alt="Switch on Allow from this source" width="300">

Tap **Install**.

<img src="screenshots/phone/app-install.png" alt="Tap Install" width="300">

Does it say the app is unknown? Tap **Install anyway**. You may have to tap **More details** first.

<img src="screenshots/phone/app-play-protect.png" alt="Tap Install anyway" width="300">

## Step 3. Download and install our app

On your phone, open the [Releases page](../../../releases/latest). Scroll down to **Assets**. Tap **ID6-App-Installer-Android.apk**.

<img src="screenshots/phone/app-download.png" alt="Tap ID6-App-Installer-Android.apk under Assets" width="560">

Open the file and install it, the same way as in step 2.

## Step 4. Get the car apps

Open **ID6 App Installer**. It shows its **Terms of Use** the first time you open each new version. Read them, then tap **I agree**.

<img src="screenshots/phone/app-risk.png" alt="Tap I agree under the Terms of Use" width="300">

Does it ask about notifications? Tap **Allow**.

<img src="screenshots/phone/app-notifications.png" alt="Tap Allow" width="300">

Tap **Download** at the top.

<img src="screenshots/phone/app-get-apps.png" alt="Tap Download at the top" width="300">

Wait until it's finished. **Don't skip this.** Without it there's nothing to install.

| Wait | Finished |
| --- | --- |
| <img src="screenshots/phone/app-downloading.png" alt="Downloading the new apps" width="300"> | <img src="screenshots/phone/app-downloaded.png" alt="The download is finished" width="300"> |

You're ready to go to the car.

# Part 2: In the car

## Step 5. Switch the car on

Park somewhere safe and put the handbrake on. Press the **Start** button **without touching the brake**. Wait until the iDrive screen is fully on.

<img src="../source/web/looks/how-plug-3.jpg" alt="Press Start without touching the brake" width="420">

## Step 6. Plug the cable in

The socket is under the dashboard on the driver's side, near your knees. Plug the cable in there.

<img src="../source/web/looks/how-plug-2.jpg" alt="The socket is under the dashboard on the driver side" width="420">

Plug the other end of the cable into the adapter, and the adapter into your phone. Leave mobile data on. Now wait **one minute**.

## Step 7. Unlock the car

Open the **Bavarian app**. Wait for **two green dots**: **Ethernet** and **Internet: connected**. Then tap **Next**.

You can ignore the orange dot and "NBTApps isn't installed". Our apps don't need it.

<img src="screenshots/phone/bavarian-1-connect.png" alt="Two green dots: Ethernet and Internet" width="340">

Tap **Enable** and wait.

<img src="screenshots/phone/bavarian-2-enable.png" alt="Tap Enable" width="340">

It's finished when it says **Done — SSH is enabled.**

<img src="screenshots/phone/bavarian-3-done.png" alt="It says Done, SSH is enabled" width="340">

**Stop here.** Don't tap Next again. Steps 3 (Install) and 4 (Pair) in that app are for a different app.

**Don't switch the car off now.** That locks it again, and you'd have to repeat this step.

## Step 8. Find the car

Leave the cable in. Open **ID6 App Installer** and tap **Find car**.

<img src="screenshots/phone/app-find-car.png" alt="Tap Find car" width="300">

Wait. When the top says **Connected**, it worked. Nothing has been changed on your car yet.

| Wait | It worked |
| --- | --- |
| <img src="screenshots/phone/app-finding.png" alt="Looking for your car" width="300"> | <img src="screenshots/phone/app-found.png" alt="The top says Connected" width="300"> |

## Step 9. Choose how the apps look

You can skip this step. The apps then get their normal look.

Tap **Choose look**. Scroll down to see all the looks. Tap the one you like, then tap the blue button.

| First | Then |
| --- | --- |
| <img src="screenshots/phone/app-same-look.png" alt="Tap Choose look" width="300"> | <img src="screenshots/phone/app-look-picked.png" alt="Tap a look, then the blue button" width="300"> |

The **M look for apps** switch is off to start with: on the car the apps have no M logo and plain names, like Temps. Want M logos? Switch it on. The apps then get the M logo, and Temps is called MTemps.

<img src="screenshots/phone/app-m-branding-off.png" alt="The M switch, off to start with" width="300">

Want the apps on the car's screen in your language? Pick it under **Language for the apps**. The app downloads it, so you need internet for this. You can choose English, Bulgarian, Chinese (Simplified), Croatian, Czech, Danish, Dutch, Estonian, Finnish, French, German, Greek, Hungarian, Italian, Japanese, Latvian, Lithuanian, Norwegian, Polish, Portuguese, Romanian, Russian, Serbian, Slovak, Slovenian, Spanish, Swedish, Turkish and Ukrainian.

<img src="screenshots/phone/app-language.png" alt="The language list for the apps" width="300">

## Step 10. Choose your apps

Tap every app you want. If you didn't choose a look in step 9, the app asks for one. Tap a look, then the blue button.

| Tap an app | Choose its look |
| --- | --- |
| <img src="screenshots/phone/app-add.png" alt="Tap the apps you want" width="300"> | <img src="screenshots/phone/app-one-look.png" alt="Choose a look, then tap the blue button" width="300"> |

**Careful:** the apps under **Only for some cars** only work if your car has what the orange text says. Not sure? Don't tap them. **xDrive** is only for F-series cars with xDrive, and **DPF** only for diesels.

<img src="screenshots/phone/app-some-cars.png" alt="The apps under Only for some cars" width="300">

## Step 11. Install

Your apps now have a blue edge. Tap **Install**.

<img src="screenshots/phone/app-added.png" alt="Tap Install" width="300">

**Shift** asks how far its rev dial should go. Pick the one nearest your engine's red line, then tap the blue button.

<img src="screenshots/phone/app-mshift.png" alt="Shift asks for its rev range" width="300">

**Strobe** asks which car picture you want. **BM3** and **MGFlasher** ask you to confirm that your car has that tune. Tick that box only if it does. For **BM3** you can also type your own names for your four maps. Then tap the blue button.

| Strobe | BM3 and MGFlasher |
| --- | --- |
| <img src="screenshots/phone/app-mstrobe.png" alt="Strobe asks for a car picture" width="300"> | <img src="screenshots/phone/app-tune.png" alt="Tick the box only if your car has that tune" width="300"> |

Now wait about a minute. **Don't unplug the cable and don't switch the car off.**

<img src="screenshots/phone/app-installing.png" alt="Installing" width="300">

## Step 12. Restart iDrive

It says **All done**. Tap **Restart iDrive now**, then **Yes, restart**.

| First | Then |
| --- | --- |
| <img src="screenshots/phone/app-done.png" alt="Tap Restart iDrive now" width="300"> | <img src="screenshots/phone/app-restart-yes.png" alt="Tap Yes, restart" width="300"> |

The car's screen goes dark and comes back after about a minute. **That's normal.** Music, phone and navigation stop until then.

<img src="screenshots/phone/app-restarted.png" alt="iDrive is restarting" width="300">

## Step 13. Open your apps

On the car's screen, open **My Vehicle**. Your apps are in the list.

<img src="screenshots/idrive-my-vehicle.jpg" alt="My Vehicle on the iDrive screen, with the apps in the list" width="640">

Unplug the cable. **You're finished.**

# Something went wrong?

The app tells you what happened and what to do. Do what the box says, then tap the blue button.

<img src="screenshots/phone/app-locked.png" alt="A box that says what is wrong and what to do" width="300">

| What you see | What to do |
| --- | --- |
| No green dot at **Ethernet** | Push the cable and the adapter in firmly. Check that the car is switched on. Wait a minute. |
| No green dot at **Internet** | Turn mobile data on. |
| The Bavarian app can't find the car | Turn Wi-Fi off, leave mobile data on, and tap **Enable** again. |
| **Get the apps first** | You skipped step 4. Tap **Updates** at the top, then **Download**. |
| **No cable or car Wi-Fi found** | Push the cable and the adapter in firmly. Using a Wi-Fi adapter? Check that your phone is on its Wi-Fi. |
| **The car isn't answering** | Check the cable and that the car is switched on. Turn off any VPN. Tap **Try again**. Still nothing? Turn **Ethernet tethering** off in your phone's hotspot settings, then unplug the cable from the phone and plug it back in. |
| **Your car is still locked** | Do step 7 again, then tap **Try again**. The car locks itself every time it's switched off or iDrive restarts. |
| **Still locked**, but you did step 7 | Is **Ethernet tethering** on in your phone's hotspot settings? Open **For experts**, type the **Head unit** address the Bavarian app shows and tap **Check car**. This hasn't been tested on a car yet. |
| **The car didn't accept the password** | Someone unlocked your car with another tool. Open **For experts** and type that tool's password in **Root SSH password**. |
| **Couldn't tell your screen size** | Open **For experts**, choose your screen size and tap **Check car**. Most cars are 1280 × 480. Wide screens, such as the 7 Series (G12) and the M6 (F13), are 1440 × 540. |
| **Your iDrive version isn't supported yet** | The apps don't work on your car yet. Nothing was changed. Send us diagnostics (below) if you want it supported. |

This is where **For experts** is. The red boxes show the password and the screen size.

<img src="screenshots/phone/app-experts.png" alt="The password and the screen size under For experts" width="300">

## Still stuck? Send us diagnostics

Keep the cable plugged in. Tap **Get diagnostics** at the top, then the blue **Get diagnostics** button.

| First | Then |
| --- | --- |
| <img src="screenshots/phone/app-diagnostics.png" alt="Tap Get diagnostics at the top" width="300"> | <img src="screenshots/phone/app-diagnostics-box.png" alt="Tap the blue Get diagnostics button" width="300"> |

Tap **Copy address**, then **Share report**, and choose your email app. Send it to **calgondd@gmail.com**. Write what went wrong, and your car's model and year.

<img src="screenshots/phone/app-diagnostics-send.png" alt="Tap Share report" width="300">

The file is also in your **Downloads**. The Bavarian app shows your car's VIN. Cover it before you post a picture of it anywhere.

# Later: update or remove apps

First do steps 5 to 8 again.

**Update everything:** tap **Update all**, then tap **Install**. Each app shows the look it will get. Tap **Look** under its name to change it.

<img src="screenshots/phone/app-update-all.png" alt="Tap Update all, then Install" width="300">

**Update or remove one app:** tap the app, choose **Update** or **Remove**, then tap **Install** at the bottom.

| Tap an app | Choose |
| --- | --- |
| <img src="screenshots/phone/app-on-your-car.png" alt="Tap an app under On your car" width="300"> | <img src="screenshots/phone/app-car-app-sheet.png" alt="Choose Update or Remove" width="300"> |

**Remove everything:** tap **Remove all apps** at the top, then **Yes, remove all**. You can add the apps again at any time.

| First | Then |
| --- | --- |
| <img src="screenshots/phone/app-remove-all.png" alt="Tap Remove all apps" width="300"> | <img src="screenshots/phone/app-remove-all-yes.png" alt="Tap Yes, remove all" width="300"> |

**See if there are newer apps:** tap **Updates** at the top. You need internet for this.

<img src="screenshots/phone/app-updates.png" alt="Tap Updates at the top" width="300">

# Using a Wi-Fi adapter

**Nobody has tested this on a car yet.** A cable is the safer choice.

<img src="../source/web/looks/how-plug-wifi.jpg" alt="A Wi-Fi ENET adapter" width="420">

1. Do all of part 1 at home first.
2. Do step 5. Then plug the Wi-Fi adapter into the car's socket instead of the cable.
3. Turn **mobile data on**. Then open your phone's Wi-Fi list and join the adapter's Wi-Fi. Its name and password are usually printed on it. Does your phone say this Wi-Fi has no internet? Choose to **stay connected**.

   <img src="../source/web/looks/how-plug-join.jpg" alt="Join the adapter's Wi-Fi" width="420">

4. Do steps 7 to 12. If the Bavarian app can't find the car over Wi-Fi, use a cable.
5. Stay next to the car, on the adapter's Wi-Fi, until everything is finished. Then unplug the adapter.

**Using an MHD adapter?** Its Wi-Fi name must say **MHD ENET**. With **MHD CAN** or **MHD KLINE** it can't reach iDrive.

**Our app can't get in?** Some adapters give the car another address, such as 192.168.16.x. Open **For experts**, type the head unit address the Bavarian app shows and tap **Check car**. If our app then says you reached the wrong part of iDrive, use the head unit's other address.

Plug in one or the other, not both: with both, the app asks you to choose and the two choices look the same.

---

The pictures show an example, not a real car. Some boxes from Android are drawings, so yours can look a little different.

Only do this while parked. You use this software at your own risk.
