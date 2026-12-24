# SoftMPU for the MuzCell music card

## Downloads

- [SOFTMPU.EXE](https://github.com/Tronix286/MuzCell/blob/main/software/SOFTMPU/SOFTMPU.EXE)
- [HDPMI32I.EXE](https://github.com/Tronix286/IMFC/blob/main/software/MPUPM/release/HDPMI32I.EXE) (protected-mode games only)
- [MPUPM.EXE](https://github.com/Tronix286/IMFC/blob/main/software/MPUPM/release/MPUPM.EXE) (protected-mode games only)

## 1. What it is

SoftMPU is a DOS TSR that emulates an MPU-401 (port 330h) and sends the game's MIDI data to the
**MuzCell music card** instead of a real MPU-401. The game believes it has an MPU-401 with General MIDI,
and SoftMPU translates the MIDI events into card commands: voice selection, level control, voice allocation and so on.

Usage:
```
softmpu.exe /mpu:330 /output:mcell[=xxx]
where =xxx - MuzCell port address
```

## 2. Real-mode games (and DOS4GW games with real-mode Miles drivers)

Use this for real-mode games and for DOS4GW games whose Miles music driver runs in real mode
(for example Warcraft II, Heroes of Might and Magic II).

A memory manager must be loaded in `CONFIG.SYS`:

```
DEVICE=C:\DOS\HIMEM.SYS
DEVICE=C:\DOS\EMM386.EXE
```

Before starting the game (in `AUTOEXEC.BAT` or in the game's batch file):

```
softmpu /mpu:330 /output:mcell
```

In the game's setup choose **General MIDI / MPU-401** music (port 330h).

## 3. Protected-mode games (Doom, Doom II, Duke Nukem 3D, Rise of the Triad)

The music driver of these games runs in protected mode, so ports 330h/331h have to be trapped
at the DPMI host level. Three TSRs are needed, **in exactly this order**:

```
HDPMI32i -r -x
softmpu /mpu:330 /output:mcell
MPUPM
```

Then, in the same session before starting the game:

```
SET DOS32A=/DPMITST:1
```

### Required: DOS/32A from the fork

The games must run on the **DOS/32A from the fork** [calculatetech/dos32a](https://github.com/calculatetech/dos32a).
**DOS/32A 26.1.2** was tested. The `/DPMITST:1` parameter has no effect in the original versions. Without it and without the fork, DOS/32A
picks VCPI instead of DPMI, ports 330h/331h are not trapped and the game does not see the MIDI device (Doom II is silent,
Duke Nukem 3D with General Sound says it cannot initialise the music device).

1. Get `DOS32A.EXE` from the fork. There are two ways:
   - put it in the game directory in place of `DOS4GW.EXE` (keep the original as `DOS4GW.OLD`);
   - or start the game through it: `DOS32A.EXE <game executable>.EXE`.
2. Add `SET DOS32A=/DPMITST:1` to `AUTOEXEC.BAT` or to the game's batch file, after `HDPMI32i` is loaded.
3. In the game's setup choose General MIDI / MPU-401 music (port 330h).

### Example `AUTOEXEC.BAT`

```
HDPMI32i -r -x
softmpu /mpu:330 /output:mcell
MPUPM
SET DOS32A=/DPMITST:1
```

### Known issues

- `HDPMI32i` runs with IOPL0, and DOS4GW games with Sound Blaster digital effects can become very slow
  (SB sound loops, the machine appears to freeze). This does not happen with the DOS/32A from the fork.
- If there is no music, make sure `HDPMI32i` is loaded **before** `MPUPM` and that `SET DOS32A=/DPMITST:1` was executed before starting the game.
- Real-mode games (section 2) need neither `HDPMI32i` nor `MPUPM`.

---

# Русская версия

# SoftMPU для Музыкальной Ячейки MuzCell

## Где взять файлы

- [SOFTMPU.EXE](https://github.com/Tronix286/MuzCell/blob/main/software/SOFTMPU/SOFTMPU.EXE)
- [HDPMI32I.EXE](https://github.com/Tronix286/IMFC/blob/main/software/MPUPM/release/HDPMI32I.EXE) (только для игр защищённого режима)
- [MPUPM.EXE](https://github.com/Tronix286/IMFC/blob/main/software/MPUPM/release/MPUPM.EXE) (только для игр защищённого режима)

## 1. Что это

SoftMPU - резидентная программа для DOS, которая эмулирует MPU-401 (порт 330h) и выводит MIDI-данные игры на карту
**MuzCell музыкальная ячейка** (MuzCell) вместо настоящего MPU-401. Игра считает, что у неё есть MPU-401 и General MIDI,
а SoftMPU переводит MIDI-события в команды карты: выбор тембров, управление уровнем, распределение голосов и так далее.

Параметры запуска:
```
softmpu.exe /mpu:330 /output:mcell[=xxx]
где =xxx - адрес порта музякальной ячеки (необязательно)
```

## 2. Игры реального режима (и DOS4GW с драйверами Miles реального режима)

Подходит для игр реального режима и для игр на DOS4GW, у которых музыкальный драйвер Miles работает в реальном режиме
(например, Warcraft II, Heroes of Might and Magic II).

В `CONFIG.SYS` должен быть загружен менеджер памяти:

```
DEVICE=C:\DOS\HIMEM.SYS
DEVICE=C:\DOS\EMM386.EXE
```

Перед запуском игры (в `AUTOEXEC.BAT` или в bat-файле игры):

```
softmpu /mpu:330 /output:mcell
```

В настройках игры выберите музыку **General MIDI / MPU-401** (порт 330h).

## 3. Игры защищённого режима (Doom, Doom II, Duke Nukem 3D, Rise of the Triad)

Музыкальный драйвер этих игр работает в защищённом режиме, поэтому порты 330h/331h приходится перехватывать
на уровне DPMI-хоста. Нужны три резидентные программы, **строго в таком порядке**:

```
HDPMI32i -r -x
softmpu /mpu:330 /output:mcell
MPUPM
```

Затем в том же сеансе перед запуском игры:

```
SET DOS32A=/DPMITST:1
```

### Обязательно: DOS/32A из форка

Игры нужно запускать с расширителем **DOS/32A из форка** [calculatetech/dos32a](https://github.com/calculatetech/dos32a).
Проверялась версия **DOS/32A 26.1.2**. Параметр `/DPMITST:1` в исходных версиях не действует; без него и без форка DOS/32A
выбирает VCPI вместо DPMI, порты 330h/331h не перехватываются, и игра не видит MIDI-устройство (Doom II молчит,
Duke Nukem 3D с General Sound сообщает, что не может инициализировать музыкальное устройство).

1. Возьмите `DOS32A.EXE` из форка. Есть два способа:
   - положить его в каталог игры вместо `DOS4GW.EXE` (оригинал сохраните как `DOS4GW.OLD`);
   - либо запускать игру через него: `DOS32A.EXE <имя файла игры.EXE>`.
2. Добавьте в `AUTOEXEC.BAT` или в bat-файл игры строку `SET DOS32A=/DPMITST:1` после загрузки `HDPMI32i`.
3. В настройках игры выберите музыку General MIDI / MPU-401 (порт 330h).

### Пример `AUTOEXEC.BAT`

```
HDPMI32i -r -x
softmpu /mpu:330 /output:mcell
MPUPM
SET DOS32A=/DPMITST:1
```

### Известные особенности

- `HDPMI32i` работает с IOPL0, и игры на DOS4GW с цифровыми эффектами Sound Blaster могут сильно тормозить
  (звук SB зацикливается, машина «зависает»). С DOS/32A из форка этого нет.
- Если музыки нет, убедитесь, что `HDPMI32i` загружен **до** `MPUPM`, а `SET DOS32A=/DPMITST:1` выполнен перед запуском игры.
- Для реального режима (раздел 2) `HDPMI32i` и `MPUPM` не нужны.
