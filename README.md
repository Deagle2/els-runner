# Signed RISC-V Job Runner

Run a signed program on the Shrike FPGA through an NXP FRDM-MCXN236. The PC signs the program, the NXP's EdgeLock ELS verifies it, and Shrike's RP2040 loads it into a PicoRV32 CPU in the FPGA. The result and an NXP-signed receipt return to the PC. 
```text
PC ──USB── NXP J10 (MCU-Link VCom)
             NXP J11 ──USB── Shrike USB-C (RP2040 + FPGA)
```

**Do not swap J10 and J11.**

--- 

| Part | Job |
| --- | --- |
| PC/your system | Signs a 32-word RISC-V program with a private key, sends it, verifies the receipt|
| Shrike FPGA | Hosts and executes the PicoRV32 core|
| RP2040 | Comms between ELS core and FPGA |
|MCXN236 | **EdgeLock (ELS)** hardware hashes the program, verifies signature (security gate), and signs the receipt|


## Setup

![Setup](docs/setup.jpg)



## Windows quickstart

```powershell
git clone https://github.com/Deagle2/els-runner.git
cd els-runner
git submodule update --init upstream/shrike
```

The submodule update fetches `upstream/shrik`e (pinned to commit `62d245c`) without recursing into upstream's own submodules (`lib/micropython`, `lib/shrike_arduino`)
 

### 1. Install software

- Install [Python 3 for Windows](https://www.python.org/downloads/windows/) (the `py` launcher must work).
- Follow NXP's [FRDM-MCXN236 setup guide](https://www.nxp.com/document/guide/getting-started-with-frdm-mcxn236%3AGS-FRDM-MCXN236): install MCUXpresso for VS Code and use its Installer for Arm GCC, CMake, Ninja, and pyOCD. Import the **FRDM-MCXN236 SDK** as a Remote Archive. The build script looks for it at `%USERPROFILE%\NXP\frdm_mcxn236\mcuxsdk`; if yours is elsewhere, pass `-Sdk <path>` to `tools\build.ps1`.
- Install the pyOCD device pack:

```powershell
$PyOcd = (Get-ChildItem "$env:USERPROFILE\.mcuxpressotools\.mcux-venv-*\Scripts\pyocd.exe" | Select-Object -First 1).FullName
& $PyOcd pack install MCXN236VDF
```

Set up the PC Python packages and generate your own signing key:

```powershell
py -m venv .venv
.\.venv\Scripts\python.exe -m pip install mpremote cryptography pyserial
.\.venv\Scripts\python.exe host\make_dev_key.py
```

Keep `host\developer_private_key.pem` private. The generated public key is compiled into the NXP firmware. The key script runs only once; it refuses to replace an existing key.

### 2. Prepare Shrike (once, connected to the PC via USB-C)

Leave the NXP board unplugged for this step. Connect only the Shrike USB-C directly to the PC.

Shrike needs [Vicharak's custom MicroPython firmware](https://vicharak-in.github.io/shrike/getting_started.html), which provides `import shrike`. Check it with:

```powershell
.\.venv\Scripts\python.exe -m mpremote exec "import shrike; print('shrike OK')"
```

Now copy this project's runner and FPGA bitstream to Shrike:

```powershell
.\tools\provision_shrike.ps1
```

The final listing should contain `main.py`, `els_job_runner.py`, and `shrike_picorv32.bin`. The script backs up an existing `main.py` as `main.py.bak`; it overwrites existing files named `els_job_runner.py` and `shrike_picorv32.bin`, so save those first if needed. **Unplug Shrike from the PC** when done. 

### 3. Flash the NXP (PC connected to J10 via USB-C)

Connect the PC to NXP **J10**. Leave Shrike unplugged for now. 
- If SWD flashing fails, ensure **JP8 is shorted and JP7 is open**.

```powershell
.\tools\build.ps1
.\tools\flash.ps1
```

In Windows **Device Manager → Ports (COM & LPT)**, find the **MCU-Link VCom Port** and note its COM number.

### 4. Connect both boards and run

Connect Shrike USB-C to NXP **J11**. Keep PC → NXP **J10** connected. The RP2040 loads the stored bitstream into the FPGA on boot; no separate FPGA cable or per-run provisioning is needed.

Run the test with your MCU-Link COM number (COM8 is only an example):

```powershell
.\.venv\Scripts\python.exe host\signed_job_test.py COM8
```

Allow a few seconds for startup. The test rejects a tampered job, then runs two correctly signed jobs: one with an intentionally wrong expected sum must return **`RESULT=1`**, and the normal `regalu` program must return **`RESULT=3`**. It also verifies both NXP receipt signatures. 

- [The regalu program and SPI loader (pinned as submodule)](https://github.com/vicharak-in/shrike/tree/62d245cf9193d6e55c61cd502a13215ee175a374/examples/shrike_picorv32)


###  Expected Output

```bash 
Tampered job: AUTH_REJECT
Signed wrong-result job: AUTH_OK, RESULT=1
Signed regalu job: AUTH_OK, RESULT=3
ELS receipts: verified
PASS
```

#### Why `RESULT=3`?

`RESULT` is the 2-bit value from the
`regalu` RV32I conformance program (in `signed_job_test.py`): it tests
`add, sub, sll, srl, sra, and, or, xor, slt, sltu`, sums the results (expected
`150`), and stores `3` on success.
- RESULT == {`3` = PASS, `1` = wrong value, `0` = CPU never stored (trap/hang)}.

---
## If something fails

- **`mpremote` cannot find Shrike:** connect only Shrike to the PC during step 2; check that Vicharak MicroPython is installed.
- **Build cannot find the SDK/tools:** check the MCUXpresso install, or run `tools\build.ps1 -Sdk <path-to-mcuxsdk>`.
- **SWD `No ACK`:** power off, seat JP8's shorting cap, leave JP7 open, then retry.
- **No Shrike connection:** check Shrike → **J11** and PC → **J10**.
- **Wrong COM port:** use the MCU-Link VCom number from Device Manager; close any other serial monitor before running the test.
- **Valid job gets `AUTH_REJECT`:** the PC private key and NXP public key differ. Rebuild and reflash with the matching generated header.
- If `main.py` and `main.py.bak` both exist & the backup is disposable then:
```python
  .\.venv\Scripts\python.exe -m mpremote exec "import os; os.remove('main.py.bak')"
```

---
Built with the NXP MCUXpresso SDK, [Vicharak's Shrike PicoRV32 example](upstream/shrike/examples/shrike_picorv32) (git submodule, pinned), and Claire Wolf's PicoRV32 core. See [LICENSE](LICENSE) for license terms.
