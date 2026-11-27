# Fase 7 – notas técnicas (bio4.exe 1.0.6, PE 0x53510F46, SHA256 9D88AAD7…EAF04)

| Função | VA | Prólogo | Convenção |
|---|---|---|---|
| SetMotion (thunk 0x40B163) | 0x00660F30 | `55 8B EC 83 EC 5C A1 A0 25 C3 00 33 C5` | cdecl, 8 args: `(model, MI, data, remapTable, blend, mode, float frame, char flag)` |
| MotionUpdate (thunk 0x406C17) | 0x00662920 | `55 8B EC 81 EC 38 01 00 00 A1 A0 25 C3 00 33 C5` | cdecl, `(model, int)`; `MI = model + 0x1D8` |

Equivale às funções do SDK 1.1.0 (0x6611A0 / 0x662B90) com deslocamento constante −0x270.

Dentro de SetMotion (lido do disassembly): grava `[MI+0]=data`, `[MI+0x40]=mode`, `[MI+0x44]=(flags & 0x7BFFFFFF)|0x4000000`, `[MI+0x42]=0`, zera `+0x48..+0xA4`, `+0x20=float(u16 data[0])`, `+0x30=data[2]`, `+0x38=data+3`, `+0x34=data+3+2*trilhas`, relocaliza a tabela de ponteiros se ainda relativa (`cmp [tab], [MI]; jae`), `[MI+4]=tabela`, `+0xC4=+0xC5=blend`.
Chamadas nativas (2018 sites): flag=0 em 1425; (blend,mode) mais comuns (3,1),(5,1),(0,1),(0,5),(5,5). A DLL usa blend=6, mode=5 (loop), flag=0.

Desvio: 5 bytes (`E9 rel32`) gravados com `lock cmpxchg8b` nos 8 primeiros bytes (função alinhada em 16); trampolim com os 9 bytes originais + `jmp` de volta.
