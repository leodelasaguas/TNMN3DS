<p align="center">
  <img src="docs/img/portada.png" alt="That's Not My Neighbor 3DS" width="100%">
</p>

<h1 align="center">That's Not My Neighbor — Port fan para Nintendo 3DS</h1>

<p align="center">
  <b>Proyecto fan, no oficial y gratuito</b>, publicado con permiso del autor.<br>
  <i>That's Not My Neighbor</i> es obra de <b>Nachosama Games</b> (Ignacio Alvarado Monge).<br>
  Si te gusta, <a href="https://store.steampowered.com/app/3431040/">compra el original en Steam</a>.
</p>

<p align="center">
  <a href="https://github.com/leodelasaguas/TNMN3DS/releases/latest"><b>⬇ Descargar el .cia</b></a> ·
  <a href="#instalación">Instalación</a> ·
  <a href="#controles">Controles</a> ·
  <a href="#english">English</a>
</p>

---

## Estado

| Parte | Estado |
|---|---|
| Tutorial | ✅ Completo |
| Modo Campaña | ✅ Completo: se juega de principio a fin, con sus finales |
| Registro | 🟡 Álbum de carteles de «Se busca»; estadísticas y logros todavía no |
| Modo Pesadilla | 🔜 Próximamente |
| Arcade, Personalizado y Cartas | ⬜ Todavía no están |
| Idiomas | Español e inglés |

La Campaña se desbloquea al completar el Tutorial, como en el original.

## Capturas

<p align="center">
  <img src="docs/img/titulo.png" width="400">
  <img src="docs/img/menu.png" width="400">
</p>
<p align="center">
  <img src="docs/img/tutorial.png" width="400">
  <img src="docs/img/campana.png" width="400">
</p>
<p align="center">
  <img src="docs/img/lista.png" width="400">
  <img src="docs/img/carpeta.png" width="400">
</p>
<p align="center">
  <img src="docs/img/checklist.png" width="400">
  <img src="docs/img/modos.png" width="400">
</p>

## Instalación

Necesitas una 3DS o 2DS con [custom firmware Luma3DS](https://3ds.hacks.guide/).

**Con QR (sin sacar la SD):** abre **FBI** → *Remote Install* → *Scan QR Code* y apunta a:

<p align="center"><img src="docs/img/qr.png" alt="QR de descarga del .cia" width="260"></p>

**Con la SD:** descarga `TNMN3DS.cia` de [Releases](https://github.com/leodelasaguas/TNMN3DS/releases/latest), cópialo a `SD:/cias/`
y en FBI elige *SD* → `cias` → *Install CIA*.

**Sonido:** si no se oye nada, vuelca el firmware de audio una vez: `L + Abajo + Select`
(menú Rosalina) → *Miscellaneous options* → *Dump DSP firmware*.

Las partidas y el certificado final (`certificado.bmp`) se guardan en `SD:/3ds/tnmn3ds/`.
Desinstalar el juego no borra esa carpeta: si no quieres dejar restos, usa antes
*Ajustes* → **Borrar datos**.

## Controles

| Botón | Acción |
|---|---|
| Pantalla táctil | Menús, documentos, carpeta y teléfono |
| `A` | Avanzar diálogo / llamar al siguiente |
| `B` | Cerrar documento o teléfono |
| `R` / `L` | Dejar pasar / denegar |
| `X` | Teléfono |
| `START` | Pausa |

Para marcar, toca un número del dial, arrástralo hasta el tope y suelta.

## Problemas y sugerencias

Abre un [issue](https://github.com/leodelasaguas/TNMN3DS/issues) indicando tu modelo de consola, qué estabas haciendo y, si puedes, una foto.

## Créditos

- **Juego original:** Nachosama Games. Arte, música y textos pertenecen a sus autores.
- **Port a 3DS:** [leodelasaguas](https://github.com/leodelasaguas), con ayuda de IA.
- **Herramientas:** devkitPro, libctru, citro2d, GDRE Tools, makerom y bannertool.

La licencia MIT cubre **solo el código** de este repositorio. El contenido del juego no es libre:
el permiso del autor es para este port gratuito. No lo vendas.

Para compilarlo, mira [tools/README.md](tools/README.md).

---

## English

**Unofficial, free fan port** of *That's Not My Neighbor* for Nintendo 3DS, published with the
author's permission. The original game is by **Nachosama Games** —
[buy it on Steam](https://store.steampowered.com/app/3431040/).

- **Status:** Tutorial and Campaign complete; the records screen has the wanted poster album; Nightmare mode is coming soon; Arcade, Custom and Card modes are not in yet.
- **Install:** on a 3DS with Luma3DS, scan the QR above with FBI, or install `TNMN3DS.cia` from [Releases](https://github.com/leodelasaguas/TNMN3DS/releases/latest).
- **Languages:** English and Spanish (change it in Settings).
