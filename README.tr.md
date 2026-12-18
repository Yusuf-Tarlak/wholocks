# kilit

[English](README.md) | **Türkçe**

[![CI](https://github.com/Yusuf-Tarlak/wholocks/actions/workflows/ci.yml/badge.svg)](https://github.com/Yusuf-Tarlak/wholocks/actions/workflows/ci.yml)
[![Sürüm](https://img.shields.io/github/v/release/Yusuf-Tarlak/wholocks?label=s%C3%BCr%C3%BCm)](https://github.com/Yusuf-Tarlak/wholocks/releases/latest)
![Dil](https://img.shields.io/badge/dil-C11-blue)
![Platform](https://img.shields.io/badge/platform-Windows-0078D6)
[![Lisans](https://img.shields.io/badge/lisans-MIT-green)](LICENSE)

Windows'ta bir dosyayı hangi işlemin kilitlediğini bulur, istersen o işlemi kapatır.

Bir dosyayı silmeye çalışıp *"Dosya başka bir programda açık olduğundan eylem tamamlanamıyor"* uyarısını aldığın, ama hangi program olduğunu öğrenemediğin oldu mu? `kilit` bu soruyu komut satırından yanıtlar.

```
> kilit report.xlsx

C:\Users\yusuf\Desktop\report.xlsx: locked by 1 process
  [17224] Microsoft Excel  (Application, started 2026-07-07 09:14)
         C:\Program Files\Microsoft Office\root\Office16\EXCEL.EXE
```

## İndir

Dosyaları [son sürüm](https://github.com/Yusuf-Tarlak/wholocks/releases/latest) sayfasından indirebilirsin:

- `kilit.exe`: komut satırı aracı
- `kilit-gui.exe`: sürükle bırak penceresi

İkisi de 64-bit Windows için tek başına çalışan dosyalardır, kurulum gerekmez. `kilit.exe`'yi her terminalden kullanmak için `PATH` üzerindeki bir klasöre koy. Dosyalar dijital olarak imzalı olmadığı için Windows SmartScreen ilk açılışta uyarı gösterebilir (Ek bilgi, sonra Yine de çalıştır).

## Özellikler

- Dosyayı kilitleyen her işlemi listeler: PID, ad, tür, başlama zamanı, çalıştırılabilir dosya yolu
- `-k` kilitleyen işlemleri onay alarak sonlandırır. Kritik sistem işlemleri reddedilir.
- `-j` betikler için JSON çıktısı verir, `-q` yalnızca çıkış kodu döndürür
- `kilit-gui.exe`: dosyayı pencereye sürükle, kilitleyenleri listede gör, tek tıkla sonlandır
- Küçük dosyalar, sıfır bağımlılık, kurulum yok
- Gerçek bir özel kilide karşı çalışan entegrasyon testleri, her push'ta CI'da koşar

## Kullanım

```
kilit [options] <file> [<file> ...]

  -k, --kill     terminate the locking processes (asks first; see -y)
  -y, --yes      don't ask for confirmation before killing
  -j, --json     machine-readable JSON output
  -q, --quiet    no output, exit code only
  -h, --help     show this help
  -V, --version  show version
```

| Seçenek | Ne yapar |
|---------|----------|
| `-k`, `--kill` | kilitleyen işlemleri sonlandırır (önce sorar; bkz. `-y`) |
| `-y`, `--yes` | sonlandırmadan önce onay sormaz |
| `-j`, `--json` | makinenin okuyabileceği JSON çıktısı |
| `-q`, `--quiet` | çıktı yok, yalnızca çıkış kodu |
| `-h`, `--help` | yardımı gösterir |
| `-V`, `--version` | sürümü gösterir |

### Çıkış kodları

| Kod | Anlamı |
|-----|--------|
| 0   | dosya(lar) kilitli değil |
| 1   | en az bir dosya kilitli |
| 2   | hata (dosya bulunamadı, hatalı kullanım, erişim reddedildi) |

Bu sayede `kilit` betiklerde rahatça kullanılır:

```powershell
kilit -q build\app.dll
if ($LASTEXITCODE -eq 1) { Write-Host "DLL hala kullaniliyor" }
```

### JSON çıktısı

```
> kilit -j report.xlsx
[
  {"file": "C:\\Users\\yusuf\\Desktop\\report.xlsx", "locked": true, "processes": [
    {"pid": 17224, "name": "Microsoft Excel", "type": "Application",
     "started": "2026-07-07T09:14:03",
     "path": "C:\\Program Files\\Microsoft Office\\root\\Office16\\EXCEL.EXE"}
  ]}
]
```

## Arayüz

`kilit-gui.exe`'yi çalıştırıp bir dosyayı pencereye bırak ya da dosyayı argüman olarak ver (Gezgin'de dosyayı exe'nin üzerine sürüklemek de olur). Kilitleyen işlemler listede görünür; birini seçip *End selected process* düğmesine bas. Arayüz düz Win32'dir ve CLI ile aynı [rm_core.c](src/rm_core.c) dosyasını kullanır.

![Bir dosyayı kilitleyen işlemi gösteren kilit-gui](docs/kilit-gui.png)

## Nasıl çalışıyor?

`kilit`, Windows Restart Manager API'sini kullanır (`RmStartSession` / `RmRegisterResources` / `RmGetList`). Bu, Windows Installer'ın bir dosyayı değiştirmeden önce hangi uygulamaların kapatılması gerektiğini bulmak için kullandığı mekanizmanın aynısıdır. Açık handle'ları taramaktan daha güvenilirdir: handle'ları çekirdek tarafında işlemlerle eşleştirir, uygulama adlarını çözer ve her PID'yi işlemin başlama zamanıyla birlikte tutar, böylece yeniden kullanılan PID'ler yanlış tanınmaz.

### Sınırlamalar

- Çekirdeğin ya da System işleminin (PID 4) tuttuğu kilitler bir işleme atfedilemez. Silme yine başarısız olabilse de dosya kilitli değil olarak görünür.
- Bazı korumalı işlemler, yönetici olmayan sorgulardan çalıştırılabilir dosya yolunu gizler; kilit yine de PID ve adlarını gösterir.
- Klasörlerde değil, dosyalarda çalışır.

## Derleme

MinGW-w64 gcc gerekir (örneğin [WinLibs](https://winlibs.com/)):

```
gcc -std=c11 -O2 -Wall -Wextra -municode -o kilit.exe src/kilit.c src/rm_core.c -lrstrtmgr
gcc -std=c11 -O2 -Wall -Wextra -municode -mwindows -o kilit-gui.exe src/kilit_gui.c src/rm_core.c -lrstrtmgr -lcomctl32 -lcomdlg32 -lshell32
```

ya da doğrudan `build.bat` / `make` çalıştır. Win32 API dışında başka bağımlılık yoktur.

## Testler

```
make test
```

`lockholder` yardımcısını derler (bir dosyayı paylaşım bayrağı olmadan açar), ardından [test/run_tests.ps1](test/run_tests.ps1) dosyasını çalıştırır: tespit, PID eşleşmesi, JSON geçerliliği, sonlandırma davranışı ve çıkış kodları gerçek bir özel kilide karşı doğrulanır. Aynı testler her push'ta CI'da da çalışır.

## Lisans

[MIT](LICENSE)
