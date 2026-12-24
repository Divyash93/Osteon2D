<div align="center">

# Osteon2D

**Windows के लिए एक मुफ़्त 2D स्केलेटल एनिमेशन एडिटर, जिसका सोर्स कोड उपलब्ध है।**

[English](../../README.md) · हिन्दी · [Español](README.es.md) · [简体中文](README.zh-CN.md) · [日本語](README.ja.md) · [Português (BR)](README.pt-BR.md)

</div>

## Osteon2D क्या है?

Osteon2D एक नेटिव डेस्कटॉप एडिटर है जिसमें आप अपनी आर्टवर्क पर बोन (हड्डियाँ) बनाते हैं, उनसे इमेज या मेश जोड़ते हैं, और समय के साथ पोज़ की कीफ़्रेम बनाकर 2D किरदारों को एनिमेट करते हैं। यह एक छोटी नेटिव एक्ज़ीक्यूटेबल (C++20, Direct3D 11, Dear ImGui) है; ब्राउज़र, अलग रनटाइम या अकाउंट की ज़रूरत नहीं।

> **Spine से प्रेरित, उसकी नकल नहीं।** Osteon2D, Esoteric Software के [Spine](https://esotericsoftware.com) से प्रेरित है, लेकिन इसका इरादा पूरे सॉफ़्टवेयर की प्रतिकृति बनाना **नहीं** है। यह अपने कोड और अपनी दिशा वाला स्वतंत्र प्रोजेक्ट है। जहाँ उचित हो, यह सार्वजनिक रूप से प्रलेखित Spine JSON फ़ॉर्मेट पढ़ता और लिखता है।

## डाउनलोड

नवीनतम इंस्टॉलर **[Releases पेज](https://github.com/Divyash93/Osteon2D/releases/latest)** से लें: `OsteonSetup.exe` (इंस्टॉलर, एडमिन अधिकार नहीं चाहिए) या `Osteon-0.3.3-win64.zip` (पोर्टेबल)। ज़रूरत: Windows 10/11 (x64) और Direct3D 11 GPU। यह अभी शुरुआती (early alpha) संस्करण 0.3.3 है।

Osteon2D उपयोग गाइड (अंग्रेज़ी में): [docs/USER_GUIDE.md](../USER_GUIDE.md)।

## मुख्य सुविधाएँ

- **रिगिंग:** बोन, स्लॉट, स्किन, ड्रॉ ऑर्डर, Pose/Create टूल, Rotate/Translate/Scale/Shear गिज़्मो।
- **आर्ट:** रीजन, मेश, लिंक्ड मेश, बाउंडिंग बॉक्स, क्लिपिंग, पाथ; **PSD**, एक इमेज या कई इमेज इम्पोर्ट।
- **वेट्स:** Bind, Auto, Smooth, Prune, ब्रश और डायरेक्ट पेंटिंग।
- **कंस्ट्रेंट:** IK, ट्रांसफ़ॉर्म, पाथ और फ़िज़िक्स।
- **एनिमेशन:** डोपशीट, ग्राफ़ एडिटर, ऑटो की, प्रीव्यू।
- **आउटपुट:** `.ost`, Spine JSON, PNG सीक्वेंस, GIF, वीडियो, टेक्स्चर एटलस।
- ऑटो-सेव और क्रैश रिकवरी, हर बदलाव पर Undo/Redo।

## रनटाइम (शामिल)

**Unity** (C#), **Godot 4** (GDScript), **वेब** (WebGL, PixiJS 8, Phaser 3) और **C / C++** (SDL 3, raylib) के रनटाइम उपलब्ध हैं। इन्हें Releases पेज से डाउनलोड करें: `com.osteon2d.runtime-<संस्करण>.tgz` (Unity: Package Manager > + > Add package from tarball, या Add package from git URL में `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.3.3`), `Osteon2D-Godot-<संस्करण>.zip`, `Osteon2D-Web-<संस्करण>.zip` और `Osteon2D-C-<संस्करण>.zip`। Unity वाला अभी असली Unity में चलाकर जाँचा नहीं गया है। बाइनरी `.skel` निर्यात प्रायोगिक है। उपयोग गाइड (अंग्रेज़ी में): [docs/runtimes/USER_GUIDE.md](../runtimes/USER_GUIDE.md)।

## भाषाएँ

यह README छह भाषाओं में है। एडिटर का इंटरफ़ेस 8 भाषाओं में उपलब्ध है (सेटिंग्स > सामान्य > भाषा): अंग्रेज़ी, स्पेनिश, फ़्रेंच, जर्मन, पुर्तगाली (BR), हिन्दी, सरलीकृत चीनी और जापानी। स्टेटस संदेश और लंबे सहायता पाठ अंग्रेज़ी में रहते हैं। हिन्दी बिना टेक्स्ट शेपिंग के दिखती है।

## लाइसेंस और कानूनी जानकारी

Osteon2D **Osteon 2D Community License (OCL) 1.0** के अंतर्गत है ([LICENSE](../../LICENSE)): उपयोग और बदलाव मुफ़्त हैं, और इससे बनाई चीज़ें (गेम, एनिमेशन) आप बेच सकते हैं, लेकिन Osteon2D को ख़ुद नहीं बेच सकते। थर्ड-पार्टी कोड के लाइसेंस [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md) में हैं। Osteon2D एक स्वतंत्र प्रोजेक्ट है और Esoteric Software से जुड़ा, समर्थित या प्रायोजित नहीं है; "Spine" Esoteric Software LLC का ट्रेडमार्क है।
