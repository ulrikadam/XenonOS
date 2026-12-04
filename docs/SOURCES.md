# Références consultées le 29 novembre 2026

Les affirmations techniques reposent sur les projets amont et sur la lecture
de leur code, pas sur la seule réponse de la conversation précédente.

| Source | Usage dans ce jalon |
| --- | --- |
| [BadUpdate](https://github.com/grimdoomer/Xbox360BadUpdate) | Prérequis 17559 et caractère non persistant |
| [ABadAvatar](https://github.com/shutterbug2000/ABadAvatar) | Déclenchement par avatar et prérequis associés |
| [FreeMyXe](https://github.com/FreeMyXe/FreeMyXe) | Lancement de XeLL depuis l'exécution temporaire |
| [Guide Free60](https://free60.org/Hacks/Bad_Update_Hack/) | Chaîne ABadAvatar → FreeMyXe → XeLL documentée |
| [Fusesets Free60](https://free60.org/Hardware/Fusesets/) | Mise à jour système et compteurs anti-retour |
| [XeLL figé](https://github.com/Free60Project/xell-reloaded/tree/b1bb00b51df8ec3da7aa18bafdd52b46a3306225) | Formats ELF, recherche de fichiers et chemins de flash |
| [libxenon figé](https://github.com/Free60Project/libxenon/tree/1334a0ff48c467974b84cdf5927352196cc33eab) | Contrat matériel de transfert vers un ELF |
| [Distribution officielle Zig](https://ziglang.org/download/index.json) | Version 0.14.1, Clang/LLD 19.1.7 avec cible PowerPC |

Fichiers amont particulièrement utiles :

- [Chargeur ELF](https://github.com/Free60Project/libxenon/blob/1334a0ff48c467974b84cdf5927352196cc33eab/libxenon/drivers/elf/elf.c)
- [Transfert CPU](https://github.com/Free60Project/libxenon/blob/1334a0ff48c467974b84cdf5927352196cc33eab/libxenon/drivers/elf/elf_run.S)
- [Entrée de référence](https://github.com/Free60Project/libxenon/blob/1334a0ff48c467974b84cdf5927352196cc33eab/libxenon/startup/xenon/startup_from_xell.S)
- [Recherche et chargement des fichiers XeLL](https://github.com/Free60Project/xell-reloaded/blob/b1bb00b51df8ec3da7aa18bafdd52b46a3306225/source/lv2/file.c)

Lu pour les interruptions des appareils, jamais recopié ni livré
([EXCEPTIONS.md](EXCEPTIONS.md)) :

- [`2.6.21/linux-2.6.20-xenon.diff`](https://github.com/Free60Project/linux-kernel-xbox360/blob/master/2.6.21/linux-2.6.20-xenon.diff),
  Linux pour Xbox 360, licence GPL v2 (ou suivantes pour une partie).
  25 428 octets ; empreinte Git, la même que celle publiée par GitHub :
  `1924faf5c530660f8c13dac650a1476b0a5356f9` ; SHA-256 :
  `5db2ded08e05201c3653c4d1a755db5a48c209d6ea42fb3f34782179cbe897e5`.

Le SHA-256 de l'archive Zig a été confronté au champ `shasum` de l'index
officiel. Il s'agit d'une vérification d'intégrité via cette source HTTPS,
pas d'une vérification de signature indépendante.
SHA-256 attendu :
`554f5378228923ffd558eac35e21af020c73789d87afeabf4bfd16f2e6feed2c`.

Les dépôts tiers consultés restent dans le dossier de travail ; aucun de leurs
binaires de démarrage ou de leurs fichiers exploit n'est livré dans XenonOS.
