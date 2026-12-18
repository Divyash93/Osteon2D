<div align="center">

# Osteon2D

**Un editor gratuito de animación esquelética 2D para Windows, con el código fuente disponible.**

[English](../../README.md) · [हिन्दी](README.hi.md) · Español · [简体中文](README.zh-CN.md) · [日本語](README.ja.md) · [Português (BR)](README.pt-BR.md)

</div>

## ¿Qué es Osteon2D?

Osteon2D es un editor de escritorio nativo en el que dibujas una jerarquía de huesos sobre tu arte, les asignas imágenes o mallas y animas personajes 2D con poses clave a lo largo del tiempo. Es un único ejecutable pequeño (C++20, Direct3D 11, Dear ImGui): sin navegador, sin runtime aparte y sin cuenta.

> **Inspirado en Spine, no una copia.** Osteon2D se inspira en [Spine](https://esotericsoftware.com) de Esoteric Software, pero **no pretende replicar todo el software**. Es un proyecto independiente, con su propio código y su propia dirección. Cuando tiene sentido, lee y escribe el formato JSON de Spine, documentado públicamente.

## Descarga

Consigue el instalador más reciente en la **[página de Releases](https://github.com/Divyash93/Osteon2D/releases/latest)**: `OsteonSetup.exe` (instalador, sin derechos de administrador) o `Osteon-0.4.0-win64.zip` (portable). Requisitos: Windows 10/11 (x64) y una GPU Direct3D 11. Es software en fase alfa temprana (versión 0.4.0).

Guía de uso de Osteon2D (en inglés): [docs/USER_GUIDE.md](../USER_GUIDE.md).

## Características

- **Rigging:** huesos, slots, skins, orden de dibujo, herramientas Pose/Create y gizmos Rotate/Translate/Scale/Shear.
- **Arte:** regiones, mallas, mallas enlazadas, cajas delimitadoras, recorte, rutas; importación de **PSD**, una imagen o varias imágenes.
- **Pesos:** Bind, Auto, Smooth, Prune, pincel y pintura directa.
- **Restricciones:** IK, transformación, rutas y física.
- **Animación:** dopesheet, editor de gráficas, Auto Key y vista previa.
- **Salida:** `.ost`, JSON de Spine, secuencias PNG, GIF, vídeo y atlas de texturas.
- Autoguardado con recuperación ante fallos; deshacer y rehacer en cada cambio.

## Runtimes (incluidos)

Hay runtimes para **Unity** (C#), **Godot 4** (GDScript), la **web** (WebGL, PixiJS 8, Phaser 3) y **C / C++** (SDL 3, raylib). Descárgalos en la página de Releases: `com.osteon2d.runtime-<versión>.tgz` (Unity: Package Manager > + > Add package from tarball, o Add package from git URL con `https://github.com/Divyash93/Osteon2D.git?path=runtimes/unity/com.osteon2d.runtime#v0.4.0`), `Osteon2D-Godot-<versión>.zip`, `Osteon2D-Web-<versión>.zip` y `Osteon2D-C-<versión>.zip`. El de Unity todavía no se ha probado dentro de Unity real. La exportación binaria `.skel` es experimental. Guía de uso (en inglés): [docs/runtimes/USER_GUIDE.md](../runtimes/USER_GUIDE.md).

## Idiomas

Este README está disponible en seis idiomas. La interfaz del editor está disponible en 8 idiomas (Ajustes > General > Idioma): inglés, español, francés, alemán, portugués (BR), hindi, chino simplificado y japonés. Los mensajes de estado y los textos de ayuda largos siguen en inglés.

## Licencia y aviso legal

Osteon2D se publica bajo la **Osteon 2D Community License (OCL) 1.0** ([LICENSE](../../LICENSE)): uso y modificación gratuitos, y puedes vender lo que crees con él (juegos, animaciones), pero no vender Osteon2D en sí. El código de terceros conserva su propia licencia ([THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md)). Osteon2D es un proyecto independiente, sin afiliación, respaldo ni patrocinio de Esoteric Software; «Spine» es una marca registrada de Esoteric Software LLC.
