// The fork's own on-screen texts in the game's language (ui_text_switch.h).
#include "ui_text_switch.h"

#include <switch.h>

#include <cstdint>
#include <cstdlib>
#include <string>

#include "../console_language.h"  // system_language (#152)
#include "../fan_translation.h"
#include "../overlay/hostui.h"
#include "../runtime.h"

namespace ui_text {
namespace {

const Texts kEnglish = {
    "WWHD: first start",
    "The graphics have not been prepared on this console yet.",
    "On this first start some textures may look black and some objects may appear a moment late: the console "
    "prepares each graphics effect the first time it is drawn. It gets better as you play, and what is prepared is "
    "kept for the next starts.",
    "Prepare graphics now",
    "Next, choose your Quest Log (or start a new game you do not save): the game then visits every place by itself "
    "behind a loading screen (about 30-40 minutes, best docked) and restarts at the title screen, ready. Your saves "
    "are not touched.",
    "Play now",
    "The console prepares the most common graphics first behind a loading screen (about 20 minutes; B there to play "
    "at once). Prepare graphics stays in the settings menu: hold Minus (-) in the game, Video tab.",

    "WWHD: new in this version",
    "Prepare graphics: the console can now prepare the graphics of the whole game at once, so that places you have "
    "not visited yet are not black or late the first time.",
    "The game visits every place by itself behind a loading screen (about 30-40 minutes, best docked), then "
    "restarts at the title screen, ready. Your saves are not touched. What is already prepared on this console goes "
    "faster.",
    "Later",
    "This message does not show again. Prepare graphics stays in the settings menu: hold Minus (-) in the game, "
    "Video tab.",

    "WWHD: the game's files were not found",
    "WWHD needs your own copy of the game in %s/ (the folders code/, content/ and meta/), as "
    "tools/switch/make_sd.py lays it out from your dump (INSTALL.md).",
    "Missing: %s",
    "Copy the build/sd/ folder made by make_sd.py to the root of the SD card, then start the game again.",
    "Press + to close.",

    "Preparing graphics",
    "%zu of %zu",
    "starting",
    "About %d min left",
    "Working out the time left...",
    "The game is visiting every place by itself to prepare its graphics, with the sound and rumble off. It restarts "
    "at the title screen when it is done. Your saves are not touched.",
    "Stopping after this place... What is done is kept.",
    "Keep holding B to stop",
    "Hold B to stop. What is done is kept, and Prepare graphics continues from here next time.",

    "Prepare graphics (experimental)",
    "Stop preparing graphics",
    "What is prepared so far is kept; Prepare graphics continues from here next time.",
    "The console prepares each graphics effect the first time it is drawn, so new places can look black or show "
    "objects late for a few seconds. Prepare graphics does it for the whole game at once: the game visits every "
    "place by itself (30-40 minutes, best docked), then restarts at the title screen. Your saves are not touched.",
    "The battery is at %u%%: connect the charger or dock the console first.",
    "Continue preparing graphics (%zu of %zu done)",
    "Prepare graphics again",
    "Prepare graphics",
    "Done on this console. Again is only useful after an update that changed the graphics.",

    "Graphics ready: the whole game has been prepared on this console.",
    "Preparing graphics: %zu of %zu (%s)%s. To stop: hold B.",
    ", about %d min left",
    "Preparing graphics: %s. The game restarts.",
    "complete",
    "stopped (start it again to continue)",
    "a place did not load; start it again to continue",
    "Preparing graphics: done. Close the game and start it again (your saves are as they were).",
    "already running",
    "start a game first (your Quest Log, or a new game you do not save)",
    "could not copy the Quest Log files (is the SD card full?)",
    "Prepare graphics: choose your Quest Log (or start a new game you do not save) and it begins by itself.",
    "Preparing the graphics",
    "First start: the console prepares the graphics of the game once, so that places are not black or late the first time. This takes about 20 minutes, best docked.",
    "Starting the game...",
    "Reading the game's graphics...",
    "%zu of %zu",
    "B: play now (what is left goes on in the background)",
    "Removes the black shadows and missing effects that appear the first time a place is drawn, because the "
    "console has no shader cache yet, and prepares the Switch for much smoother play afterwards. It visits the "
    "whole game once by itself (30-40 minutes, best docked). Over 90% of the shaders can be prepared; a few "
    "cannot be compiled.",
};

const Texts kSpanish = {
    "WWHD: primer arranque",
    "Los gráficos aún no se han preparado en esta consola.",
    "En este primer arranque algunas texturas pueden verse negras y algunos objetos pueden aparecer con un momento "
    "de retraso: la consola prepara cada efecto gráfico la primera vez que se dibuja. Mejora a medida que juegas, y "
    "lo preparado se guarda para los siguientes arranques.",
    "Preparar los gráficos ahora",
    "Después elige tu diario (o empieza una partida nueva que no guardes): el juego visita entonces cada lugar por "
    "sí solo detrás de una pantalla de carga (unos 30-40 minutos, mejor con la consola en la base) y vuelve a la "
    "pantalla de título, listo. Tus partidas no se tocan.",
    "Jugar ahora",
    "La consola prepara primero los gráficos más comunes detrás de una pantalla de carga (unos 20 minutos; B allí "
    "para jugar enseguida). Preparar gráficos sigue en los ajustes: mantén pulsado Menos (-) en el juego, pestaña "
    "Imagen.",

    "WWHD: novedad en esta versión",
    "Preparar gráficos: la consola ya puede preparar de una vez los gráficos de todo el juego, para que los lugares "
    "que aún no has visitado no se vean negros ni tarden la primera vez.",
    "El juego visita cada lugar por sí solo detrás de una pantalla de carga (unos 30-40 minutos, mejor con la "
    "consola en la base) y después vuelve a la pantalla de título, listo. Tus partidas no se tocan. Lo que esta "
    "consola ya tiene preparado va más rápido.",
    "Más tarde",
    "Este mensaje no volverá a aparecer. Preparar gráficos sigue en los ajustes: mantén pulsado Menos (-) en el "
    "juego, pestaña Imagen.",

    "WWHD: no se encuentran los archivos del juego",
    "WWHD necesita tu propia copia del juego en %s/ (las carpetas code/, content/ y meta/), tal como la "
    "prepara tools/switch/make_sd.py a partir de tu volcado (INSTALL.md).",
    "Falta: %s",
    "Copia la carpeta build/sd/ que crea make_sd.py en la raíz de la tarjeta SD y vuelve a abrir el juego.",
    "Pulsa + para cerrar.",

    "Preparando los gráficos",
    "%zu de %zu",
    "empezando",
    "Quedan unos %d min",
    "Calculando el tiempo que queda...",
    "El juego está visitando cada lugar por sí solo para preparar sus gráficos, sin sonido ni vibración. Al "
    "terminar vuelve a la pantalla de título. Tus partidas no se tocan.",
    "Parando tras este lugar... Lo hecho se conserva.",
    "Mantén B para parar",
    "Mantén pulsado B para parar. Lo hecho se conserva y la próxima vez Preparar gráficos sigue desde aquí.",

    "Preparar gráficos (experimental)",
    "Parar la preparación",
    "Lo preparado hasta ahora se conserva; la próxima vez Preparar gráficos sigue desde aquí.",
    "La consola prepara cada efecto gráfico la primera vez que se dibuja, así que los lugares nuevos pueden verse "
    "negros o mostrar objetos con retraso durante unos segundos. Preparar gráficos lo hace para todo el juego de una "
    "vez: el juego visita cada lugar por sí solo (30-40 minutos, mejor con la consola en la base) y después vuelve a "
    "la pantalla de título. Tus partidas no se tocan.",
    "La batería está al %u%%: conecta el cargador o pon la consola en la base primero.",
    "Seguir preparando los gráficos (%zu de %zu hechos)",
    "Preparar los gráficos otra vez",
    "Preparar los gráficos",
    "Hecho en esta consola. Repetirlo solo sirve tras una actualización que cambie los gráficos.",

    "Gráficos listos: todo el juego está preparado en esta consola.",
    "Preparando los gráficos: %zu de %zu (%s)%s. Para parar: mantén B.",
    ", quedan unos %d min",
    "Preparando los gráficos: %s. El juego se reinicia.",
    "terminado",
    "parado (vuelve a lanzarlo para seguir)",
    "un lugar no cargó; vuelve a lanzarlo para seguir",
    "Preparación terminada. Cierra el juego y vuelve a abrirlo (tus partidas están como estaban).",
    "ya está en marcha",
    "empieza antes una partida (tu diario, o una partida nueva que no guardes)",
    "no se pudieron copiar los archivos del diario (¿está llena la tarjeta SD?)",
    "Preparar gráficos: elige tu diario (o empieza una partida nueva que no guardes) y empezará sola.",
    "Preparando los gráficos",
    "Primer arranque: la consola prepara una vez los gráficos del juego, para que los lugares no se vean negros ni tarden la primera vez. Tarda unos 20 minutos, mejor con la consola en la base.",
    "Arrancando el juego...",
    "Leyendo los gráficos del juego...",
    "%zu de %zu",
    "B: jugar ya (lo que falte sigue en segundo plano)",
    "Quita las sombras negras y los efectos que faltan la primera vez que se dibuja un lugar, porque la consola "
    "aún no tiene los shaders en caché, y hace que después el juego vaya mucho más fluido. Visita todo el juego "
    "una vez por sí solo (30-40 minutos, mejor con la consola en la base). Se puede preparar más del 90% de los "
    "shaders; unos pocos no se pueden compilar.",
};

const Texts kFrench = {
    "WWHD : premier démarrage",
    "Les graphismes n'ont pas encore été préparés sur cette console.",
    "Lors de ce premier démarrage, certaines textures peuvent apparaître noires et certains objets s'afficher avec "
    "un léger retard : la console prépare chaque effet graphique la première fois qu'il est dessiné. Cela s'améliore "
    "en jouant, et ce qui est préparé est conservé pour les démarrages suivants.",
    "Préparer les graphismes maintenant",
    "Choisissez ensuite votre journal (ou une nouvelle partie non sauvegardée) : le jeu visite alors chaque lieu tout "
    "seul derrière un écran de chargement (environ 30-40 minutes, de préférence sur la station d'accueil), puis "
    "revient à l'écran titre, prêt. Vos sauvegardes ne sont pas touchées.",
    "Jouer maintenant",
    "La console prépare d'abord les graphismes les plus courants derrière un écran de chargement (environ 20 "
    "minutes ; B pour jouer tout de suite). Préparer les graphismes reste dans les réglages : maintenez Moins (-) en "
    "jeu, onglet Image.",

    "WWHD : nouveau dans cette version",
    "Préparer les graphismes : la console peut maintenant préparer en une fois les graphismes de tout le jeu, pour "
    "que les lieux pas encore visités ne soient ni noirs ni en retard la première fois.",
    "Le jeu visite chaque lieu tout seul derrière un écran de chargement (environ 30-40 minutes, de préférence sur la "
    "station d'accueil), puis revient à l'écran titre, prêt. Vos sauvegardes ne sont pas touchées. Ce qui est déjà "
    "préparé sur cette console va plus vite.",
    "Plus tard",
    "Ce message ne s'affichera plus. Préparer les graphismes reste dans les réglages : maintenez Moins (-) en jeu, "
    "onglet Image.",

    "WWHD : fichiers du jeu introuvables",
    "WWHD a besoin de votre propre copie du jeu dans %s/ (les dossiers code/, content/ et meta/), telle que "
    "tools/switch/make_sd.py la prépare à partir de votre dump (INSTALL.md).",
    "Manquant : %s",
    "Copiez le dossier build/sd/ créé par make_sd.py à la racine de la carte SD, puis relancez le jeu.",
    "Appuyez sur + pour fermer.",

    "Préparation des graphismes",
    "%zu sur %zu",
    "démarrage",
    "Environ %d min restantes",
    "Calcul du temps restant...",
    "Le jeu visite chaque lieu tout seul pour préparer ses graphismes, sans son ni vibrations. Il revient à l'écran "
    "titre à la fin. Vos sauvegardes ne sont pas touchées.",
    "Arrêt après ce lieu... Ce qui est fait est conservé.",
    "Maintenez B pour arrêter",
    "Maintenez B pour arrêter. Ce qui est fait est conservé, et la préparation reprendra d'ici la prochaine fois.",

    "Préparer les graphismes (expérimental)",
    "Arrêter la préparation",
    "Ce qui est préparé est conservé ; la préparation reprendra d'ici la prochaine fois.",
    "La console prépare chaque effet graphique la première fois qu'il est dessiné : les nouveaux lieux peuvent donc "
    "paraître noirs ou afficher des objets en retard pendant quelques secondes. Préparer les graphismes le fait pour "
    "tout le jeu en une fois : le jeu visite chaque lieu tout seul (30-40 minutes, de préférence sur la station "
    "d'accueil), puis revient à l'écran titre. Vos sauvegardes ne sont pas touchées.",
    "La batterie est à %u%% : branchez le chargeur ou placez la console sur sa station d'abord.",
    "Continuer la préparation (%zu sur %zu faits)",
    "Préparer les graphismes à nouveau",
    "Préparer les graphismes",
    "Fait sur cette console. Recommencer n'est utile qu'après une mise à jour qui change les graphismes.",

    "Graphismes prêts : tout le jeu est préparé sur cette console.",
    "Préparation des graphismes : %zu sur %zu (%s)%s. Pour arrêter : maintenez B.",
    ", environ %d min restantes",
    "Préparation des graphismes : %s. Le jeu redémarre.",
    "terminée",
    "arrêtée (relancez-la pour continuer)",
    "un lieu ne s'est pas chargé ; relancez-la pour continuer",
    "Préparation terminée. Fermez le jeu et relancez-le (vos sauvegardes sont intactes).",
    "déjà en cours",
    "lancez d'abord une partie (votre journal, ou une nouvelle partie non sauvegardée)",
    "impossible de copier les fichiers du journal (la carte SD est-elle pleine ?)",
    "Préparer les graphismes : choisissez votre journal (ou une nouvelle partie non sauvegardée) et elle démarrera toute seule.",
    "Préparation des graphismes",
    "Premier démarrage : la console prépare une fois les graphismes du jeu, pour que les lieux ne soient ni noirs ni en retard la première fois. Environ 20 minutes, de préférence sur la station d'accueil.",
    "Démarrage du jeu...",
    "Lecture des graphismes du jeu...",
    "%zu sur %zu",
    "B : jouer maintenant (le reste continue en arrière-plan)",
    "Supprime les ombres noires et les effets manquants qui apparaissent la première fois qu'un lieu est dessiné, "
    "car la console n'a pas encore de shaders en cache, et rend le jeu bien plus fluide ensuite. Le jeu visite "
    "tout seul chaque lieu une fois (30-40 minutes, de préférence sur la station d'accueil). Plus de 90 % des "
    "shaders peuvent être préparés ; quelques-uns ne peuvent pas être compilés.",
};

const Texts kGerman = {
    "WWHD: erster Start",
    "Die Grafik wurde auf dieser Konsole noch nicht vorbereitet.",
    "Beim ersten Start können manche Texturen schwarz aussehen und manche Objekte etwas verzögert erscheinen: Die "
    "Konsole bereitet jeden Grafikeffekt vor, wenn er zum ersten Mal gezeichnet wird. Das wird beim Spielen besser, "
    "und Vorbereitetes bleibt für die nächsten Starts erhalten.",
    "Grafik jetzt vorbereiten",
    "Wähle danach deinen Spielstand (oder starte ein neues Spiel, das du nicht speicherst): Das Spiel besucht dann "
    "hinter einem Ladebildschirm jeden Ort von selbst (etwa 30-40 Minuten, am besten in der Station) und startet "
    "fertig im Titelbildschirm neu. Deine Spielstände werden nicht verändert.",
    "Jetzt spielen",
    "Die Konsole bereitet zuerst die häufigsten Grafiken hinter einem Ladebildschirm vor (etwa 20 Minuten; B dort, "
    "um sofort zu spielen). Grafik vorbereiten bleibt im Einstellungsmenü: Halte im Spiel Minus (-), Reiter Bild.",

    "WWHD: neu in dieser Version",
    "Grafik vorbereiten: Die Konsole kann jetzt die Grafik des ganzen Spiels auf einmal vorbereiten, damit noch nicht "
    "besuchte Orte beim ersten Mal weder schwarz noch verzögert sind.",
    "Das Spiel besucht hinter einem Ladebildschirm jeden Ort von selbst (etwa 30-40 Minuten, am besten in der "
    "Station) und startet dann fertig im Titelbildschirm neu. Deine Spielstände werden nicht verändert. Was auf "
    "dieser Konsole schon vorbereitet ist, geht schneller.",
    "Später",
    "Diese Meldung erscheint nicht wieder. Grafik vorbereiten bleibt im Einstellungsmenü: Halte im Spiel Minus (-), "
    "Reiter Bild.",

    "WWHD: Spieldateien nicht gefunden",
    "WWHD braucht deine eigene Kopie des Spiels in %s/ (die Ordner code/, content/ und meta/), so wie "
    "tools/switch/make_sd.py sie aus deinem Dump anlegt (INSTALL.md).",
    "Fehlt: %s",
    "Kopiere den von make_sd.py erstellten Ordner build/sd/ ins Hauptverzeichnis der SD-Karte und starte das Spiel "
    "neu.",
    "Drücke + zum Beenden.",

    "Grafik wird vorbereitet",
    "%zu von %zu",
    "Start",
    "Noch etwa %d Min.",
    "Restzeit wird berechnet...",
    "Das Spiel besucht jeden Ort von selbst, um seine Grafik vorzubereiten, ohne Ton und Vibration. Danach startet es "
    "im Titelbildschirm neu. Deine Spielstände werden nicht verändert.",
    "Halt nach diesem Ort... Bisheriges bleibt erhalten.",
    "B weiter halten zum Anhalten",
    "Halte B zum Anhalten. Bisheriges bleibt erhalten, und es geht beim nächsten Mal hier weiter.",

    "Grafik vorbereiten (experimentell)",
    "Vorbereitung anhalten",
    "Bisher Vorbereitetes bleibt erhalten; beim nächsten Mal geht es hier weiter.",
    "Die Konsole bereitet jeden Grafikeffekt vor, wenn er zum ersten Mal gezeichnet wird; neue Orte können daher "
    "einige Sekunden schwarz sein oder Objekte verzögert zeigen. Grafik vorbereiten erledigt das für das ganze Spiel "
    "auf einmal: Das Spiel besucht jeden Ort von selbst (30-40 Minuten, am besten in der Station) und startet dann im "
    "Titelbildschirm neu. Deine Spielstände werden nicht verändert.",
    "Der Akku ist bei %u%%: Schließe zuerst das Ladegerät an oder stelle die Konsole in die Station.",
    "Vorbereitung fortsetzen (%zu von %zu erledigt)",
    "Grafik erneut vorbereiten",
    "Grafik vorbereiten",
    "Auf dieser Konsole erledigt. Erneut lohnt sich nur nach einem Update, das die Grafik ändert.",

    "Grafik bereit: Das ganze Spiel ist auf dieser Konsole vorbereitet.",
    "Grafik wird vorbereitet: %zu von %zu (%s)%s. Zum Anhalten: B halten.",
    ", noch etwa %d Min.",
    "Grafik wird vorbereitet: %s. Das Spiel startet neu.",
    "fertig",
    "angehalten (erneut starten, um fortzufahren)",
    "ein Ort wurde nicht geladen; erneut starten, um fortzufahren",
    "Vorbereitung fertig. Beende das Spiel und starte es neu (deine Spielstände sind unverändert).",
    "läuft bereits",
    "starte zuerst ein Spiel (dein Spielstand oder ein neues Spiel, das du nicht speicherst)",
    "die Spielstanddateien konnten nicht kopiert werden (ist die SD-Karte voll?)",
    "Grafik vorbereiten: Wähle deinen Spielstand (oder starte ein neues Spiel, das du nicht speicherst), dann beginnt es von selbst.",
    "Grafik wird vorbereitet",
    "Erster Start: Die Konsole bereitet die Grafik des Spiels einmal vor, damit Orte beim ersten Mal weder schwarz noch verzögert sind. Das dauert etwa 20 Minuten, am besten in der Station.",
    "Spiel wird gestartet...",
    "Grafik des Spiels wird gelesen...",
    "%zu von %zu",
    "B: jetzt spielen (der Rest läuft im Hintergrund weiter)",
    "Entfernt die schwarzen Schatten und fehlenden Effekte, die erscheinen, wenn ein Ort zum ersten Mal "
    "gezeichnet wird, weil die Konsole die Shader noch nicht im Cache hat, und sorgt danach für ein viel "
    "flüssigeres Spiel. Das Spiel besucht jeden Ort einmal von selbst (30-40 Minuten, am besten in der Station). "
    "Über 90 % der Shader lassen sich vorbereiten; einige wenige können nicht kompiliert werden.",
};

const Texts kItalian = {
    "WWHD: primo avvio",
    "La grafica non è ancora stata preparata su questa console.",
    "In questo primo avvio alcune texture potrebbero apparire nere e alcuni oggetti comparire con un attimo di "
    "ritardo: la console prepara ogni effetto grafico la prima volta che viene disegnato. Migliora man mano che "
    "giochi, e ciò che è pronto viene conservato per gli avvii successivi.",
    "Prepara la grafica ora",
    "Poi scegli il tuo diario (o inizia una nuova partita che non salvi): il gioco visita da solo ogni luogo dietro "
    "una schermata di caricamento (circa 30-40 minuti, meglio con la console nella base) e riparte dalla schermata "
    "del titolo, pronto. I tuoi salvataggi non vengono toccati.",
    "Gioca ora",
    "La console prepara prima la grafica più comune dietro una schermata di caricamento (circa 20 minuti; B lì per "
    "giocare subito). Prepara la grafica resta nelle impostazioni: tieni premuto Meno (-) nel gioco, scheda Immagine.",

    "WWHD: novità in questa versione",
    "Prepara la grafica: ora la console può preparare in una volta la grafica di tutto il gioco, così i luoghi non "
    "ancora visitati non saranno neri né in ritardo la prima volta.",
    "Il gioco visita da solo ogni luogo dietro una schermata di caricamento (circa 30-40 minuti, meglio con la "
    "console nella base) e poi riparte dalla schermata del titolo, pronto. I tuoi salvataggi non vengono toccati. "
    "Ciò che è già pronto su questa console va più veloce.",
    "Più tardi",
    "Questo messaggio non apparirà più. Prepara la grafica resta nelle impostazioni: tieni premuto Meno (-) nel "
    "gioco, scheda Immagine.",

    "WWHD: file del gioco non trovati",
    "WWHD ha bisogno della tua copia del gioco in %s/ (le cartelle code/, content/ e meta/), come la "
    "prepara tools/switch/make_sd.py dal tuo dump (INSTALL.md).",
    "Manca: %s",
    "Copia la cartella build/sd/ creata da make_sd.py nella radice della scheda SD, poi riavvia il gioco.",
    "Premi + per chiudere.",

    "Preparazione della grafica",
    "%zu di %zu",
    "avvio",
    "Circa %d min rimasti",
    "Calcolo del tempo rimanente...",
    "Il gioco sta visitando da solo ogni luogo per preparare la grafica, senza audio né vibrazione. Alla fine "
    "riparte dalla schermata del titolo. I tuoi salvataggi non vengono toccati.",
    "Arresto dopo questo luogo... Ciò che è fatto viene conservato.",
    "Continua a tenere B per fermare",
    "Tieni premuto B per fermare. Ciò che è fatto viene conservato e la prossima volta si riprende da qui.",

    "Prepara la grafica (sperimentale)",
    "Ferma la preparazione",
    "Ciò che è pronto viene conservato; la prossima volta si riprende da qui.",
    "La console prepara ogni effetto grafico la prima volta che viene disegnato, quindi i luoghi nuovi possono "
    "apparire neri o mostrare oggetti in ritardo per qualche secondo. Prepara la grafica lo fa per tutto il gioco in "
    "una volta: il gioco visita da solo ogni luogo (30-40 minuti, meglio con la console nella base) e poi riparte "
    "dalla schermata del titolo. I tuoi salvataggi non vengono toccati.",
    "La batteria è al %u%%: collega il caricatore o metti la console nella base prima.",
    "Continua la preparazione (%zu di %zu fatti)",
    "Prepara di nuovo la grafica",
    "Prepara la grafica",
    "Fatto su questa console. Ripeterlo serve solo dopo un aggiornamento che cambia la grafica.",

    "Grafica pronta: tutto il gioco è preparato su questa console.",
    "Preparazione della grafica: %zu di %zu (%s)%s. Per fermare: tieni B.",
    ", circa %d min rimasti",
    "Preparazione della grafica: %s. Il gioco si riavvia.",
    "completata",
    "fermata (riavviala per continuare)",
    "un luogo non si è caricato; riavviala per continuare",
    "Preparazione completata. Chiudi il gioco e riaprilo (i tuoi salvataggi sono intatti).",
    "già in corso",
    "avvia prima una partita (il tuo diario, o una nuova partita che non salvi)",
    "impossibile copiare i file del diario (la scheda SD è piena?)",
    "Prepara la grafica: scegli il tuo diario (o inizia una nuova partita che non salvi) e partirà da sola.",
    "Preparazione della grafica",
    "Primo avvio: la console prepara una volta la grafica del gioco, così i luoghi non saranno neri né in ritardo la prima volta. Circa 20 minuti, meglio con la console nella base.",
    "Avvio del gioco...",
    "Lettura della grafica del gioco...",
    "%zu di %zu",
    "B: gioca ora (il resto continua in background)",
    "Elimina le ombre nere e gli effetti mancanti che compaiono la prima volta che un luogo viene disegnato, "
    "perché la console non ha ancora gli shader in cache, e poi rende il gioco molto più fluido. Il gioco visita "
    "da solo ogni luogo una volta (30-40 minuti, meglio con la console nella base). Si può preparare oltre il 90% "
    "degli shader; alcuni non si possono compilare.",
};

const Texts kPortuguese = {
    "WWHD: primeira inicialização",
    "Os gráficos ainda não foram preparados neste console.",
    "Nesta primeira inicialização algumas texturas podem ficar pretas e alguns objetos podem aparecer com um "
    "instante de atraso: o console prepara cada efeito gráfico na primeira vez que ele é desenhado. Isso melhora "
    "conforme você joga, e o que foi preparado fica guardado para as próximas inicializações.",
    "Preparar os gráficos agora",
    "Em seguida, escolha seu Quest Log (ou comece um jogo novo que você não vai salvar): o jogo então visita cada "
    "lugar sozinho por trás de uma tela de carregamento (cerca de 30-40 minutos, de preferência no modo TV) e volta "
    "à tela de título, pronto. Seus salvamentos não são alterados.",
    "Jogar agora",
    "O console prepara primeiro os gráficos mais comuns por trás de uma tela de carregamento (cerca de 20 minutos; B "
    "ali para jogar na hora). Preparar gráficos continua no menu de configurações: segure Menos (-) no jogo, aba "
    "Imagem.",

    "WWHD: novidade nesta versão",
    "Preparar gráficos: agora o console pode preparar de uma vez os gráficos do jogo inteiro, para que os lugares "
    "que você ainda não visitou não fiquem pretos nem atrasados na primeira vez.",
    "O jogo visita cada lugar sozinho por trás de uma tela de carregamento (cerca de 30-40 minutos, de preferência "
    "no modo TV) e depois volta à tela de título, pronto. Seus salvamentos não são alterados. O que já foi preparado "
    "neste console vai mais rápido.",
    "Mais tarde",
    "Esta mensagem não aparecerá de novo. Preparar gráficos continua no menu de configurações: segure Menos (-) no "
    "jogo, aba Imagem.",

    "WWHD: os arquivos do jogo não foram encontrados",
    "O WWHD precisa da sua própria cópia do jogo em %s/ (as pastas code/, content/ e meta/), do jeito que "
    "o tools/switch/make_sd.py a organiza a partir do seu dump (INSTALL.md).",
    "Faltando: %s",
    "Copie a pasta build/sd/ criada pelo make_sd.py para a raiz do cartão SD e abra o jogo de novo.",
    "Pressione + para fechar.",

    "Preparando os gráficos",
    "%zu de %zu",
    "iniciando",
    "Cerca de %d min restantes",
    "Calculando o tempo restante...",
    "O jogo está visitando cada lugar sozinho para preparar os gráficos, sem som e sem vibração. Ao terminar, ele "
    "volta à tela de título. Seus salvamentos não são alterados.",
    "Parando depois deste lugar... O que foi feito fica guardado.",
    "Continue segurando B para parar",
    "Segure B para parar. O que foi feito fica guardado, e na próxima vez Preparar gráficos continua daqui.",

    "Preparar gráficos (experimental)",
    "Parar a preparação",
    "O que foi preparado até agora fica guardado; na próxima vez Preparar gráficos continua daqui.",
    "O console prepara cada efeito gráfico na primeira vez que ele é desenhado, então lugares novos podem ficar "
    "pretos ou mostrar objetos com atraso por alguns segundos. Preparar gráficos faz isso para o jogo inteiro de uma "
    "vez: o jogo visita cada lugar sozinho (30-40 minutos, de preferência no modo TV) e depois volta à tela de "
    "título. Seus salvamentos não são alterados.",
    "A bateria está em %u%%: conecte o carregador ou coloque o console na base primeiro.",
    "Continuar a preparar os gráficos (%zu de %zu prontos)",
    "Preparar os gráficos de novo",
    "Preparar os gráficos",
    "Pronto neste console. Repetir só é útil depois de uma atualização que tenha mudado os gráficos.",

    "Gráficos prontos: o jogo inteiro foi preparado neste console.",
    "Preparando os gráficos: %zu de %zu (%s)%s. Para parar: segure B.",
    ", cerca de %d min restantes",
    "Preparando os gráficos: %s. O jogo vai reiniciar.",
    "concluído",
    "parado (inicie de novo para continuar)",
    "um lugar não carregou; inicie de novo para continuar",
    "Preparação concluída. Feche o jogo e abra-o de novo (seus salvamentos estão como estavam).",
    "já está em andamento",
    "comece um jogo primeiro (seu Quest Log, ou um jogo novo que você não vai salvar)",
    "não foi possível copiar os arquivos do Quest Log (o cartão SD está cheio?)",
    "Preparar gráficos: escolha seu Quest Log (ou comece um jogo novo que você não vai salvar) e começa sozinho.",
    "Preparando os gráficos",
    "Primeira inicialização: o console prepara uma vez os gráficos do jogo, para que os lugares não fiquem pretos nem atrasados na primeira vez. Leva cerca de 20 minutos, de preferência no modo TV.",
    "Iniciando o jogo...",
    "Lendo os gráficos do jogo...",
    "%zu de %zu",
    "B: jogar agora (o que falta continua em segundo plano)",
    "Remove as sombras pretas e os efeitos ausentes que aparecem na primeira vez que um lugar é desenhado, porque o "
    "console ainda não tem os shaders em cache, e deixa o jogo muito mais fluido depois. Ele visita o jogo inteiro "
    "uma vez sozinho (30-40 minutos, de preferência no modo TV). Mais de 90% dos shaders podem ser preparados; "
    "alguns não podem ser compilados.",
};

// the game's "language" setting (Wii U codes, hle/coreinit_misc.cpp), else the console's language
const MenuTexts kMenuEnglish = {
    // Warp tab
    .warpWarning = "Warning: warping can break the story. Going somewhere before the game gets there can leave events in "
        "that place stuck or out of order, and the game may save it. Try it on a copy of your save.",
    .warpUnlock = "I understand, show the warp destinations",
    .warpNowIn = "Now in: %.8s%s",
    .warpPending = "   (a warp is waiting for a loaded file or the current scene change)",
    .warpMain = "Main places",
    .warpAll = "Every stage",
    .warpRoomPoint = "%s  (room %d, point %d)",
    // Picture tab: resolution
    .resolution = "Resolution",
    .handheld = "Handheld",
    .docked = "Docked",
    .active = "  (active)",
    .modeHelp = "Each mode keeps its own 3D resolution and dynamic resolution;\n"
        "they apply by themselves when the console is docked or undocked.\n"
        "The 3D scene is drawn at the size chosen; the picture on screen is always 1920x1080.",
    .dynamicRes = "Dynamic resolution",
    .dynamicResHelp = "Only at 900p and 1080p. Lowers the 3D resolution, not below 720p, when the GPU alone keeps the game from the next frame rate (60, 90 or 120 fps), and raises it again when there is room. Never lowers it when the CPU is the limit.",
    .appliesDocked = "Applies when the console is docked.",
    .appliesHandheld = "Applies when the console is in handheld mode.",
    .resNow = "3D scene now: %ux%u.",
    // Picture tab: colours and effects
    .colours = "Colours and effects",
    .exposure = "Exposure",
    .exposureHelp = "Below 1 tames bright areas (sky, sea)",
    .contrast = "Contrast",
    .saturation = "Saturation",
    .gamma = "Gamma",
    .gammaHelp = "Above 1 deepens mid-tones and shadows, below 1 lifts them",
    .vibrance = "Vibrance",
    .vibranceHelp = "Makes muted colours more vivid and leaves strong colours nearly as they are. 0%: off",
    .originalColours = "Original colours",
    .vivid = "Vivid",
    .anisoLabel = "Anisotropic filtering",
    .anisoOffTip = "Off, as the game draws it. Default.",
    .anisoTip = "Sharpens textures seen at an angle (the ground ahead, walls along a path) instead of letting them\n"
        "blur. It costs GPU time, which can lower the frame rate in the busiest views (Outset's tall\n"
        "grass, the lookout): measured about 5% at 2x, 15% at 4x and 30% at 16x there; the village\n"
        "and the sea are not affected. Default: 1x (off).",
    .shadowLabel = "Shadow maps",
    .shadowFast = "Fast",
    .shadowOriginal = "Original (default)",
    .shadowHigh = "High",
    .shadowFastTip = "Draws the shadow maps at half the size: about 5-7% more frames per second in the busiest views\n"
        "(Outset's tall grass, the lookout), but straight shadow edges look wavier.",
    .shadowOriginalTip = "The game's own shadow map size, as on the Wii U. Default.",
    .shadowHighTip = "Draws the shadow maps at twice the size: sharper shadows, but about 17-20% slower in the busiest "
        "views\n"
        "(Outset's tall grass, the lookout) and more memory.",
    .ao = "Ambient occlusion",
    .aoHelp = "The soft dark corners and creases the game adds where surfaces meet. Off draws them flat and is "
        "about 1%\n"
        "faster in the busiest views (Outset's tall grass, the lookout); the real shadows stay. Default: on.",
    .fxaa = "Edge smoothing (FXAA)",
    .fxaaHelp = "Smoother edges in the 3D world; the HUD stays sharp.\n"
        "Costs a little GPU time (about 2 ms a frame).",
    .sharpenLabel = "Sharpening:",
    .sharpenOff = "Off",
    .sharpenLow = "Low",
    .sharpenMedium = "Medium",
    .sharpenHigh = "High",
    .sharpenOffTip = "Off, as the game draws it. Default.",
    .sharpenTip = "Crisper detail in the 3D world; the HUD stays as it is. At every resolution. Costs a little GPU time (about 0.5 ms a frame).",
    .upscalerLabel = "Upscaler:",
    .upscalerStretch = "Stretch",
    .upscalerStretchTip = "A plain scale-up. Used only when the 3D world is drawn below 1080p (720p, 900p, dynamic resolution, the GamePad picture).",
    .upscalerFsrTip = "AMD FSR 1: sharper edges when the 3D world is drawn below 1080p. Costs about 2.5 ms of GPU time a frame. Does nothing at 1080p. Pairs with Sharpening.",
    .upscalerSgsrTip = "Snapdragon Game Super Resolution: an edge-aware scale-up with its own mild sharpening. Default. Costs about 0.9 ms of GPU time a frame. Does nothing at 1080p.",
    .bloom = "Bloom",
    .bloomHelp = "The glow around the sky and bright places, as on the Wii U.\n"
        "Costs a little GPU time.",
    .blur = "Distance blur",
    .blurHelp = "Far places softly out of focus, as on the Wii U.\n"
        "Costs a little GPU time.",
    // Picture tab: frame rate counter
    .fpsHeading = "Frame rate counter",
    .fpsOff = "Off",
    .fpsRate = "Frame rate",
    .fpsLoad = "Frame rate and load",
    .fpsOffTip = "No counter.",
    .fpsRateTip = "Frames per second, top left.",
    .fpsLoadTip = "Frames per second plus the render thread's load, draws and GPU lag.",
    .fpsHelp = "Shows the frames per second in the top left corner of the picture.",
    .clipsHeading = "Video clips",
    .clips = "Record clips with the Capture button",
    .clipsHelp = "Hold the Capture button to save the last 30 seconds as a video in the console's album.\nUses 96 MiB of the game's memory while it is on. Off by default.",
    .clipsNotApplication = "Only when the game is started from its icon on the HOME menu, not from the Homebrew Menu.",
    .clipsOtherTitle = "Started through another game: video clips follow that game's setting.",
    .clipsUnsupported = "This console does not support video recording.",
    .clipsFailed = "The console did not accept the video buffer: clips are off (details in the log).",
    .clipsKeptUntilRestart = "Off from the next start: until then clips still work and the 96 MiB stay in use.",
    // Video tab: frame rate
    .frameRateHeading = "Frame rate",
    .fps30 = "30 fps (original)",
    .fps30Tip = "The game as it was: 30 logic steps and 30 drawn frames a second.",
    .fpsInterp = "60 fps interpolation",
    .fpsInterpTip = "The game logic keeps 30 steps a second and a blended frame is drawn between them.",
    .fpsTrue60 = "True 60 (experimental)",
    .fpsTrue60Tip = "Runs the game logic itself at 60 steps a second, which the game wasn't made for.",
    .fpsModesHelp = "Saved; takes effect at the next start.",
    .keepSpeed = "Keep game speed",
    .keepSpeedHelp = "When the console cannot draw 60 frames a second, skip in-between frames instead of slowing\n"
        "the whole game down: the game logic keeps its 30 steps a second. Off: every in-between frame\n"
        "is drawn and the game runs slower than real time. Not saved: at the next start it is on at 120 fps and off at 60.",
    .drawnLately = "In-between frames drawn lately: %.0f%%",
    // Controls tab
    .rumbleHeading = "Rumble",
    .rumble = "Rumble",
    .rumbleHelp = "The Joy-Con or the Pro Controller vibrates when the game asks for it, as the Wii U\n"
        "controllers did. Off keeps the motors still.",
    .gyroHeading = "Gyro aiming",
    .gyroAim = "Aim with the controller's gyro",
    .gyroAimHelp = "First-person aiming (bow, hookshot, boomerang, telescope, Picto Box, grappling hook) follows\n"
        "the Joy-Con, the Pro Controller or the console in handheld mode, as with the Wii U GamePad.\n"
        "The game's own Options > Gyro switch still applies, and the game ignores the motion while\n"
        "the right stick is pushed.",
    .turnBy = "Turn left/right by",
    .axisPlayer = "Player space",
    .axisYaw = "Yaw",
    .axisRoll = "Roll",
    .axisHelp = "Player space: turning the controller left or right about the real vertical, however you hold it\n"
        "(recommended). Yaw: turning it about its own vertical axis (as if it lay flat). Roll: tilting it "
        "to\n"
        "the side like a steering wheel. Tilting its top up or down always looks up or down.",
    .sensX = "Sensitivity left/right",
    .sensY = "Sensitivity up/down",
    .invert = "Invert",
    .defaultSens = "Default sensitivity",
    .recalibrate = "Recalibrate now",
    .recalibrateHelp = "Recalibrate if the view drifts while the controller rests, then put it down for a second:\n"
        "the gyro's offset is learnt anew.",
    .gyroReceiving = "Receiving motion.",
    .gyroCalibrating = "Receiving motion; calibrating (rest the controller for a second).",
    .gyroNoMotion = "A controller with a gyro is connected, no motion yet.",
    .gyroNone = "No connected controller has a gyro.",
    .gyroOff = "Gyro off.",
    .gyroStick = " The right stick is pushed: the game ignores the gyro until it is released.",
    .menuHeading = "Menu",
    .menuNote = "Minus held half a second opens this menu (a short Minus goes to the game: the Map in the single "
        "screen); B or Minus closes it.\n"
        "L / R change tabs; Plus opens Shortcuts: Y Night mode, A restarts the game, Plus quits (those two after "
        "1.5 s), B goes back.",
    // Dev tab: what a player sees before ticking the box
    .devWarn = "Tests and diagnostics for developers. Nothing here is needed to play.",
    .devShow = "Show developer options",
    .devShowHelp = "Shows the tests and diagnostics below (debug server, A/B switches, captures). Off by default.\n"
        "A debug server that is already running keeps running whether this is ticked or not.",
    // Dev tab > Updates (update_notice_switch.h)
    .updateHeading = "Updates",
    .updateCheck = "Check for updates at start",
    .updateCheckHelp = "At start, quietly asks GitHub whether a new WWHD version is out and shows the answer here "
        "(needs the internet; it never delays the game). Nothing is downloaded: to update, download the new "
        "version and run setup.bat again.",
    .updateNotice = "SwitchWakerHD %s is out (you have %s): run the installer and choose Update; your saves stay.",
    .updateNewer = "%s is out (you have %s). Download it from GitHub, run setup.bat again and copy the new wwhd.nro: "
        "your saves, settings and compiled graphics stay.",
    .updateCurrent = "Up to date (%s).",
    .updateChecking = "Checking...",
    .updateFailed = "Could not check: %s.",
    .updateDevBuild = "A development build: it does not check for updates.",
    .updateOff = "Off.",
};

const MenuTexts kMenuSpanish = {
    // Warp tab
    .warpWarning = "Atención: viajar puede romper la historia. Ir a un lugar antes de que el juego llegue allí puede "
        "dejar sus eventos atascados o desordenados, y el juego puede guardarlo. Pruébalo con una copia de tu "
        "partida.",
    .warpUnlock = "Entendido, mostrar los destinos",
    .warpNowIn = "Ahora en: %.8s%s",
    .warpPending = "   (un viaje espera a que se cargue una partida o termine el cambio de escena)",
    .warpMain = "Lugares principales",
    .warpAll = "Todas las zonas",
    .warpRoomPoint = "%s  (sala %d, punto %d)",
    // Picture tab: resolution
    .resolution = "Resolución",
    .handheld = "Portátil",
    .docked = "En la base",
    .active = "  (activo)",
    .modeHelp = "Cada modo guarda su propia resolución 3D y su resolución dinámica;\n"
        "se aplican solas al poner o quitar la consola de la base.\n"
        "La escena 3D se dibuja al tamaño elegido; la imagen en pantalla es siempre de 1920x1080.",
    .dynamicRes = "Resolución dinámica",
    .dynamicResHelp = "Solo a 900p y 1080p. Baja la resolución 3D, nunca por debajo de 720p, cuando solo la GPU impide alcanzar la siguiente tasa de fotogramas (60, 90 o 120 fps), y la vuelve a subir cuando hay margen. Nunca la baja si el límite es la CPU.",
    .appliesDocked = "Se aplica cuando la consola está en la base.",
    .appliesHandheld = "Se aplica cuando la consola está en modo portátil.",
    .resNow = "Escena 3D ahora: %ux%u.",
    // Picture tab: colours and effects
    .colours = "Colores y efectos",
    .exposure = "Exposición",
    .exposureHelp = "Por debajo de 1 suaviza las zonas brillantes (cielo, mar)",
    .contrast = "Contraste",
    .saturation = "Saturación",
    .gamma = "Gamma",
    .gammaHelp = "Por encima de 1 oscurece los tonos medios y las sombras; por debajo de 1 los aclara",
    .vibrance = "Intensidad",
    .vibranceHelp = "Aviva los colores apagados y deja los intensos casi como están. 0 %: desactivado",
    .originalColours = "Colores originales",
    .vivid = "Vivos",
    .anisoLabel = "Filtrado anisotrópico",
    .anisoOffTip = "Desactivado, como lo dibuja el juego. Por defecto.",
    .anisoTip = "Hace más nítidas las texturas vistas en ángulo (el suelo de delante, las paredes de un camino) en "
        "vez de\n"
        "dejarlas borrosas. Cuesta tiempo de GPU, que puede bajar los fps en las vistas más cargadas (la "
        "hierba alta\n"
        "de Isla Initia, el mirador): medido, un 5% a 2x, un 15% a 4x y un 30% a 16x allí; el pueblo y el "
        "mar\n"
        "no se ven afectados. Por defecto: 1x (desactivado).",
    .shadowLabel = "Mapas de sombras",
    .shadowFast = "Rápido",
    .shadowOriginal = "Original (por defecto)",
    .shadowHigh = "Alto",
    .shadowFastTip = "Dibuja los mapas de sombras a la mitad de tamaño: un 5-7% más de fps en las vistas más cargadas\n"
        "(la hierba alta de Isla Initia, el mirador), pero los bordes rectos de las sombras se ven más "
        "ondulados.",
    .shadowOriginalTip = "El tamaño de mapas de sombras del propio juego, como en Wii U. Por defecto.",
    .shadowHighTip = "Dibuja los mapas de sombras al doble de tamaño: sombras más nítidas, pero un 17-20% más lento en las "
        "vistas\n"
        "más cargadas (la hierba alta de Isla Initia, el mirador) y más memoria.",
    .ao = "Oclusión ambiental",
    .aoHelp = "Las esquinas y pliegues suavemente oscuros que el juego añade donde se juntan superficies. "
        "Desactivada, se dibujan\n"
        "planos y va un 1% más rápido en las vistas más cargadas (la hierba alta de Isla Initia, el mirador); "
        "las sombras\n"
        "reales se quedan. Por defecto: activada.",
    .fxaa = "Suavizado de bordes (FXAA)",
    .fxaaHelp = "Bordes más suaves en el mundo 3D; el HUD sigue nítido.\n"
        "Cuesta un poco de GPU (unos 2 ms por fotograma).",
    .sharpenLabel = "Nitidez:",
    .sharpenOff = "Desactivada",
    .sharpenLow = "Baja",
    .sharpenMedium = "Media",
    .sharpenHigh = "Alta",
    .sharpenOffTip = "Desactivada, como lo dibuja el juego. Por defecto.",
    .sharpenTip = "Más detalle en el mundo 3D; el HUD no cambia. En cualquier resolución. Cuesta un poco de GPU (unos 0,5 ms por fotograma).",
    .upscalerLabel = "Escalado:",
    .upscalerStretch = "Estirar",
    .upscalerStretchTip = "Escalado simple. Solo cuando el mundo 3D se dibuja por debajo de 1080p (720p, 900p, resolución dinámica, la imagen del GamePad).",
    .upscalerFsrTip = "AMD FSR 1: bordes más nítidos cuando el mundo 3D se dibuja por debajo de 1080p. Cuesta unos 2,5 ms de GPU por fotograma. No hace nada a 1080p. Combina con Nitidez.",
    .upscalerSgsrTip = "Snapdragon Game Super Resolution: un escalado que respeta los bordes, con su propia nitidez suave. Por defecto. Cuesta unos 0,9 ms de GPU por fotograma. No hace nada a 1080p.",
    .bloom = "Resplandor (bloom)",
    .bloomHelp = "El brillo alrededor del cielo y de los lugares luminosos, como en Wii U.\n"
        "Cuesta un poco de GPU.",
    .blur = "Desenfoque lejano",
    .blurHelp = "Los lugares lejanos, ligeramente desenfocados, como en Wii U.\n"
        "Cuesta un poco de GPU.",
    // Picture tab: frame rate counter
    .fpsHeading = "Contador de fps",
    .fpsOff = "No",
    .fpsRate = "Fps",
    .fpsLoad = "Fps y carga",
    .fpsOffTip = "Sin contador.",
    .fpsRateTip = "Fotogramas por segundo, arriba a la izquierda.",
    .fpsLoadTip = "Fotogramas por segundo más la carga del hilo de render, las llamadas de dibujo y el retraso de la "
        "GPU.",
    .fpsHelp = "Muestra los fotogramas por segundo en la esquina superior izquierda de la imagen.",
    .clipsHeading = "Clips de vídeo",
    .clips = "Grabar clips con el botón de captura",
    .clipsHelp = "Mantén pulsado el botón de captura para guardar los últimos 30 segundos como vídeo en el álbum de la consola.\nUsa 96 MiB de la memoria del juego mientras está activado. Desactivado por defecto.",
    .clipsNotApplication = "Solo si el juego se inicia desde su icono en el menú HOME, no desde el Homebrew Menu.",
    .clipsOtherTitle = "Iniciado a través de otro juego: los clips de vídeo siguen el ajuste de ese juego.",
    .clipsUnsupported = "Esta consola no admite la grabación de vídeo.",
    .clipsFailed = "La consola no aceptó el búfer de vídeo: los clips están desactivados (detalles en el log).",
    .clipsKeptUntilRestart = "Desactivado desde el próximo arranque: hasta entonces los clips siguen funcionando y los 96 MiB siguen en uso.",
    // Video tab: frame rate
    .frameRateHeading = "Velocidad de fotogramas",
    .fps30 = "30 fps (original)",
    .fps30Tip = "El juego tal como era: 30 pasos de lógica y 30 fotogramas dibujados por segundo.",
    .fpsInterp = "Interpolación a 60 fps",
    .fpsInterpTip = "La lógica del juego sigue a 30 pasos por segundo y se dibuja un fotograma mezclado entre ellos.",
    .fpsTrue60 = "60 reales (experimental)",
    .fpsTrue60Tip = "Ejecuta la propia lógica del juego a 60 pasos por segundo, algo para lo que el juego no se hizo.",
    .fpsModesHelp = "Se guarda; se aplica en el siguiente arranque.",
    .keepSpeed = "Mantener la velocidad del juego",
    .keepSpeedHelp = "Cuando la consola no puede dibujar 60 fotogramas por segundo, se saltan fotogramas intermedios en vez de\n"
        "ralentizar todo el juego: la lógica mantiene sus 30 pasos por segundo. Desactivado: se dibujan todos los\n"
        "intermedios y el juego va más lento que el tiempo real. No se guarda: en el siguiente arranque está activado a 120 fps y desactivado a 60.",
    .drawnLately = "Fotogramas intermedios dibujados últimamente: %.0f%%",
    // Controls tab
    .rumbleHeading = "Vibración",
    .rumble = "Vibración",
    .rumbleHelp = "Los Joy-Con o el mando Pro vibran cuando el juego lo pide, como los mandos de Wii U.\n"
        "Desactivado, los motores no se mueven.",
    .gyroHeading = "Apuntado con giroscopio",
    .gyroAim = "Apuntar con el giroscopio del mando",
    .gyroAimHelp = "El apuntado en primera persona (arco, gancho, bumerán, catalejo, Pictógrafo, garfio) sigue\n"
        "a los Joy-Con, al mando Pro o a la consola en modo portátil, como con el GamePad de Wii U.\n"
        "La opción Giroscopio del propio juego sigue contando, y el juego ignora el movimiento mientras\n"
        "se empuja el stick derecho.",
    .turnBy = "Girar a izquierda/derecha con",
    .axisPlayer = "Espacio del jugador",
    .axisYaw = "Guiñada",
    .axisRoll = "Alabeo",
    .axisHelp = "Espacio del jugador: girar el mando a izquierda o derecha sobre la vertical real, lo sujetes como lo "
        "sujetes\n"
        "(recomendado). Guiñada: girarlo sobre su propio eje vertical (como si estuviera tumbado). Alabeo: "
        "inclinarlo\n"
        "hacia un lado como un volante. Inclinar la parte de arriba hacia arriba o abajo siempre mira arriba "
        "o abajo.",
    .sensX = "Sensibilidad izquierda/derecha",
    .sensY = "Sensibilidad arriba/abajo",
    .invert = "Invertir",
    .defaultSens = "Sensibilidad por defecto",
    .recalibrate = "Recalibrar ahora",
    .recalibrateHelp = "Recalibra si la vista se desplaza con el mando quieto, y luego déjalo apoyado un segundo:\n"
        "el giroscopio vuelve a aprender su desviación.",
    .gyroReceiving = "Recibiendo movimiento.",
    .gyroCalibrating = "Recibiendo movimiento; calibrando (deja el mando quieto un segundo).",
    .gyroNoMotion = "Hay un mando con giroscopio conectado; aún no llega movimiento.",
    .gyroNone = "Ningún mando conectado tiene giroscopio.",
    .gyroOff = "Giroscopio desactivado.",
    .gyroStick = " El stick derecho está empujado: el juego ignora el giroscopio hasta que lo sueltes.",
    .menuHeading = "Menú",
    .menuNote = "Mantener Menos medio segundo abre este menú (una pulsación corta de Menos va al juego: el mapa en la "
        "pantalla única); B o Menos lo cierran.\n"
        "L / R cambian de pestaña; Más abre Atajos: Y modo nocturno, A reinicia el juego, Más sale (esos dos tras "
        "1,5 s), B vuelve.",
    // Dev tab: what a player sees before ticking the box
    .devWarn = "Pruebas y diagnósticos para desarrolladores. Nada de aquí hace falta para jugar.",
    .devShow = "Mostrar opciones de desarrollador",
    .devShowHelp = "Muestra debajo las pruebas y diagnósticos (servidor de depuración, interruptores A/B, capturas). "
        "Desactivado por defecto.\n"
        "Un servidor de depuración que ya esté en marcha sigue funcionando, esté marcado o no.",
    // Dev tab > Updates (update_notice_switch.h)
    .updateHeading = "Actualizaciones",
    .updateCheck = "Buscar actualizaciones al arrancar",
    .updateCheckHelp = "Al arrancar pregunta en silencio a GitHub si hay una versión nueva de WWHD y muestra la respuesta "
        "aquí (necesita internet; nunca retrasa el juego). No descarga nada: para actualizar, descarga la "
        "versión nueva y vuelve a ejecutar setup.bat.",
    .updateNotice = "Ya está SwitchWakerHD %s (tienes la %s): abre el instalador y elige Actualizar; tus partidas se conservan.",
    .updateNewer = "Ya está la %s (tienes la %s). Descárgala de GitHub, vuelve a ejecutar setup.bat y copia el wwhd.nro "
        "nuevo: partidas, ajustes y gráficos compilados se conservan.",
    .updateCurrent = "Al día (%s).",
    .updateChecking = "Buscando...",
    .updateFailed = "No se pudo comprobar: %s.",
    .updateDevBuild = "Versión de desarrollo: no busca actualizaciones.",
    .updateOff = "Desactivado.",
};

const MenuTexts kMenuFrench = {
    // Warp tab
    .warpWarning = "Attention : se téléporter peut casser l'histoire. Aller dans un lieu avant que le jeu n'y arrive "
        "peut bloquer ses événements ou les mélanger, et le jeu peut l'enregistrer. Essayez-le sur une copie "
        "de votre sauvegarde.",
    .warpUnlock = "J'ai compris, afficher les destinations",
    .warpNowIn = "Lieu actuel : %.8s%s",
    .warpPending = "   (une téléportation attend une partie chargée ou la fin du changement de scène)",
    .warpMain = "Lieux principaux",
    .warpAll = "Toutes les zones",
    .warpRoomPoint = "%s  (salle %d, point %d)",
    // Picture tab: resolution
    .resolution = "Résolution",
    .handheld = "Portable",
    .docked = "Sur la station",
    .active = "  (actif)",
    .modeHelp = "Chaque mode garde sa propre résolution 3D et sa résolution dynamique ;\n"
        "elles s'appliquent d'elles-mêmes quand la console est posée sur la station ou retirée.\n"
        "La scène 3D est dessinée à la taille choisie ; l'image à l'écran est toujours en 1920x1080.",
    .dynamicRes = "Résolution dynamique",
    .dynamicResHelp = "Seulement en 900p et 1080p. Baisse la résolution 3D, jamais sous 720p, quand seul le GPU empêche d'atteindre la fréquence d'images suivante (60, 90 ou 120 fps), et la remonte quand il y a de la marge. Ne la baisse jamais quand la limite est le CPU.",
    .appliesDocked = "S'applique quand la console est sur la station.",
    .appliesHandheld = "S'applique quand la console est en mode portable.",
    .resNow = "Scène 3D actuelle : %ux%u.",
    // Picture tab: colours and effects
    .colours = "Couleurs et effets",
    .exposure = "Exposition",
    .exposureHelp = "En dessous de 1, adoucit les zones claires (ciel, mer)",
    .contrast = "Contraste",
    .saturation = "Saturation",
    .gamma = "Gamma",
    .gammaHelp = "Au-dessus de 1, assombrit les tons moyens et les ombres ; en dessous de 1, les éclaircit",
    .vibrance = "Vibrance",
    .vibranceHelp = "Avive les couleurs ternes et laisse les couleurs vives presque inchangées. 0 % : désactivé",
    .originalColours = "Couleurs d'origine",
    .vivid = "Vives",
    .anisoLabel = "Filtrage anisotrope",
    .anisoOffTip = "Désactivé, comme le jeu le dessine. Par défaut.",
    .anisoTip = "Rend plus nettes les textures vues de biais (le sol devant, les murs le long d'un chemin) au lieu "
        "de\n"
        "les laisser floues. Cela coûte du temps GPU, ce qui peut baisser les fps dans les vues les plus "
        "chargées\n"
        "(les hautes herbes de l'île de l'Aurore, la tour de guet) : mesuré, environ 5 % à 2x, 15 % à 4x et "
        "30 % à 16x\n"
        "là-bas ; le village et la mer ne sont pas touchés. Par défaut : 1x (désactivé).",
    .shadowLabel = "Cartes d'ombres",
    .shadowFast = "Rapide",
    .shadowOriginal = "D'origine (par défaut)",
    .shadowHigh = "Élevé",
    .shadowFastTip = "Dessine les cartes d'ombres à moitié taille : environ 5-7 % de fps en plus dans les vues les plus "
        "chargées\n"
        "(les hautes herbes de l'île de l'Aurore, la tour de guet), mais les bords droits des ombres sont "
        "plus ondulés.",
    .shadowOriginalTip = "La taille d'origine des cartes d'ombres, comme sur Wii U. Par défaut.",
    .shadowHighTip = "Dessine les cartes d'ombres à double taille : ombres plus nettes, mais environ 17-20 % plus lent "
        "dans les vues\n"
        "les plus chargées (les hautes herbes de l'île de l'Aurore, la tour de guet) et plus de mémoire.",
    .ao = "Occlusion ambiante",
    .aoHelp = "Les coins et plis légèrement sombres que le jeu ajoute là où les surfaces se rejoignent. Désactivée, "
        "ils sont\n"
        "plats et c'est environ 1 % plus rapide dans les vues les plus chargées (les hautes herbes de l'île "
        "de l'Aurore,\n"
        "la tour de guet) ; les vraies ombres restent. Par défaut : activée.",
    .fxaa = "Lissage des contours (FXAA)",
    .fxaaHelp = "Contours plus doux dans le monde 3D ; l'interface reste nette.\n"
        "Coûte un peu de temps GPU (environ 2 ms par image).",
    .sharpenLabel = "Netteté :",
    .sharpenOff = "Désactivée",
    .sharpenLow = "Faible",
    .sharpenMedium = "Moyenne",
    .sharpenHigh = "Élevée",
    .sharpenOffTip = "Désactivée, comme le jeu le dessine. Par défaut.",
    .sharpenTip = "Détails plus nets dans le monde 3D ; l'interface ne change pas. À toutes les résolutions. Coûte un peu de temps GPU (environ 0,5 ms par image).",
    .upscalerLabel = "Mise à l'échelle :",
    .upscalerStretch = "Étirer",
    .upscalerStretchTip = "Agrandissement simple. Seulement quand le monde 3D est dessiné sous 1080p (720p, 900p, résolution dynamique, l'image du GamePad).",
    .upscalerFsrTip = "AMD FSR 1 : des contours plus nets quand le monde 3D est dessiné sous 1080p. Coûte environ 2,5 ms de GPU par image. Sans effet en 1080p. Va avec Netteté.",
    .upscalerSgsrTip = "Snapdragon Game Super Resolution : une mise à l'échelle qui suit les contours, avec sa propre netteté douce. Par défaut. Coûte environ 0,9 ms de GPU par image. Sans effet en 1080p.",
    .bloom = "Halo lumineux (bloom)",
    .bloomHelp = "La lueur autour du ciel et des endroits lumineux, comme sur Wii U.\n"
        "Coûte un peu de temps GPU.",
    .blur = "Flou de distance",
    .blurHelp = "Les lieux lointains légèrement flous, comme sur Wii U.\n"
        "Coûte un peu de temps GPU.",
    // Picture tab: frame rate counter
    .fpsHeading = "Compteur de fps",
    .fpsOff = "Non",
    .fpsRate = "Fps",
    .fpsLoad = "Fps et charge",
    .fpsOffTip = "Pas de compteur.",
    .fpsRateTip = "Images par seconde, en haut à gauche.",
    .fpsLoadTip = "Images par seconde, plus la charge du thread de rendu, les appels de dessin et le retard du GPU.",
    .fpsHelp = "Affiche les images par seconde dans le coin supérieur gauche de l'image.",
    .clipsHeading = "Clips vidéo",
    .clips = "Enregistrer des clips avec le bouton de capture",
    .clipsHelp = "Maintenez le bouton de capture pour enregistrer les 30 dernières secondes en vidéo dans l'album de la console.\nUtilise 96 Mio de la mémoire du jeu tant que c'est activé. Désactivé par défaut.",
    .clipsNotApplication = "Seulement si le jeu est lancé depuis son icône du menu HOME, pas depuis le Homebrew Menu.",
    .clipsOtherTitle = "Lancé via un autre jeu : les clips vidéo suivent le réglage de ce jeu.",
    .clipsUnsupported = "Cette console ne prend pas en charge l'enregistrement vidéo.",
    .clipsFailed = "La console n'a pas accepté la mémoire vidéo : les clips sont désactivés (détails dans le journal).",
    .clipsKeptUntilRestart = "Désactivé au prochain démarrage : d'ici là, les clips fonctionnent encore et les 96 Mio restent utilisés.",
    // Video tab: frame rate
    .frameRateHeading = "Fréquence d'images",
    .fps30 = "30 fps (d'origine)",
    .fps30Tip = "Le jeu tel qu'il était : 30 étapes de logique et 30 images dessinées par seconde.",
    .fpsInterp = "Interpolation à 60 fps",
    .fpsInterpTip = "La logique du jeu garde 30 étapes par seconde et une image intermédiaire est dessinée entre elles.",
    .fpsTrue60 = "60 réels (expérimental)",
    .fpsTrue60Tip = "Fait tourner la logique du jeu elle-même à 60 étapes par seconde, ce pour quoi le jeu n'a pas été conçu.",
    .fpsModesHelp = "Enregistré ; prend effet au prochain démarrage.",
    .keepSpeed = "Garder la vitesse du jeu",
    .keepSpeedHelp = "Quand la console ne peut pas dessiner 60 images par seconde, des images intermédiaires sont sautées au lieu de\n"
        "ralentir tout le jeu : la logique garde ses 30 étapes par seconde. Désactivé : chaque image intermédiaire\n"
        "est dessinée et le jeu tourne plus lentement que le temps réel. Non enregistré : au prochain démarrage, activé à 120 fps et désactivé à 60.",
    .drawnLately = "Images intermédiaires dessinées récemment : %.0f%%",
    // Controls tab
    .rumbleHeading = "Vibrations",
    .rumble = "Vibrations",
    .rumbleHelp = "Les Joy-Con ou la manette Pro vibrent quand le jeu le demande, comme les manettes\n"
        "Wii U. Désactivé, les moteurs restent immobiles.",
    .gyroHeading = "Visée gyroscopique",
    .gyroAim = "Viser avec le gyroscope de la manette",
    .gyroAimHelp = "La visée à la première personne (arc, grappin, boomerang, longue-vue, Picto-box, crochet) suit\n"
        "les Joy-Con, la manette Pro ou la console en mode portable, comme avec le GamePad Wii U.\n"
        "L'option Gyroscope du jeu s'applique toujours, et le jeu ignore le mouvement tant que\n"
        "le stick droit est poussé.",
    .turnBy = "Tourner à gauche/droite par",
    .axisPlayer = "Espace du joueur",
    .axisYaw = "Lacet",
    .axisRoll = "Roulis",
    .axisHelp = "Espace du joueur : tourner la manette à gauche ou à droite autour de la verticale réelle, quelle que "
        "soit la prise\n"
        "(recommandé). Lacet : la tourner autour de son propre axe vertical (comme posée à plat). Roulis : "
        "l'incliner\n"
        "sur le côté comme un volant. Incliner le haut vers le haut ou le bas regarde toujours en haut ou en "
        "bas.",
    .sensX = "Sensibilité gauche/droite",
    .sensY = "Sensibilité haut/bas",
    .invert = "Inverser",
    .defaultSens = "Sensibilité par défaut",
    .recalibrate = "Recalibrer maintenant",
    .recalibrateHelp = "Recalibrez si la vue dérive manette immobile, puis posez-la une seconde :\n"
        "le décalage du gyroscope est réappris.",
    .gyroReceiving = "Mouvement reçu.",
    .gyroCalibrating = "Mouvement reçu ; calibrage (laissez la manette immobile une seconde).",
    .gyroNoMotion = "Une manette avec gyroscope est connectée, pas encore de mouvement.",
    .gyroNone = "Aucune manette connectée n'a de gyroscope.",
    .gyroOff = "Gyroscope désactivé.",
    .gyroStick = " Le stick droit est poussé : le jeu ignore le gyroscope jusqu'à ce qu'il soit relâché.",
    .menuHeading = "Menu",
    .menuNote = "Maintenir Moins une demi-seconde ouvre ce menu (un appui court sur Moins va au jeu : la carte en "
        "écran unique) ; B ou Moins le ferme.\n"
        "L / R changent d'onglet ; Plus ouvre Raccourcis : Y mode nuit, A redémarre le jeu, Plus quitte (ces deux "
        "après 1,5 s), B revient.",
    // Dev tab: what a player sees before ticking the box
    .devWarn = "Tests et diagnostics pour les développeurs. Rien ici n'est nécessaire pour jouer.",
    .devShow = "Afficher les options développeur",
    .devShowHelp = "Affiche ci-dessous les tests et diagnostics (serveur de débogage, interrupteurs A/B, captures). "
        "Désactivé par défaut.\n"
        "Un serveur de débogage déjà lancé continue de tourner, que la case soit cochée ou non.",
    // Dev tab > Updates (update_notice_switch.h)
    .updateHeading = "Mises à jour",
    .updateCheck = "Rechercher les mises à jour au démarrage",
    .updateCheckHelp = "Au démarrage, demande discrètement à GitHub si une nouvelle version de WWHD est sortie et affiche "
        "la réponse ici (il faut Internet ; le jeu n'attend jamais). Rien n'est téléchargé : pour mettre à "
        "jour, téléchargez la nouvelle version et relancez setup.bat.",
    .updateNotice = "SwitchWakerHD %s est sortie (vous avez la %s) : lancez l'installateur et choisissez Update ; vos sauvegardes "
        "sont conservées.",
    .updateNewer = "La %s est sortie (vous avez la %s). Téléchargez-la sur GitHub, relancez setup.bat et copiez le "
        "nouveau wwhd.nro : sauvegardes, réglages et graphismes compilés sont conservés.",
    .updateCurrent = "À jour (%s).",
    .updateChecking = "Recherche...",
    .updateFailed = "Vérification impossible : %s.",
    .updateDevBuild = "Version de développement : pas de recherche de mises à jour.",
    .updateOff = "Désactivé.",
};

const MenuTexts kMenuGerman = {
    // Warp tab
    .warpWarning = "Achtung: Teleportieren kann die Geschichte kaputt machen. Wer einen Ort erreicht, bevor das Spiel "
        "dort ankommt, kann dessen Ereignisse blockieren oder durcheinanderbringen, und das Spiel kann das "
        "speichern. Probiere es mit einer Kopie deines Spielstands.",
    .warpUnlock = "Verstanden, Ziele anzeigen",
    .warpNowIn = "Jetzt in: %.8s%s",
    .warpPending = "   (ein Teleport wartet auf einen geladenen Spielstand oder den laufenden Szenenwechsel)",
    .warpMain = "Wichtige Orte",
    .warpAll = "Alle Bereiche",
    .warpRoomPoint = "%s  (Raum %d, Punkt %d)",
    // Picture tab: resolution
    .resolution = "Auflösung",
    .handheld = "Handheld",
    .docked = "In der Station",
    .active = "  (aktiv)",
    .modeHelp = "Jeder Modus behält seine eigene 3D-Auflösung und dynamische Auflösung;\n"
        "sie gelten von selbst, wenn die Konsole in die Station gestellt oder herausgenommen wird.\n"
        "Die 3D-Szene wird in der gewählten Größe gezeichnet; das Bild auf dem Bildschirm ist immer 1920x1080.",
    .dynamicRes = "Dynamische Auflösung",
    .dynamicResHelp = "Nur bei 900p und 1080p. Senkt die 3D-Auflösung, nie unter 720p, wenn allein die GPU die nächste Bildrate (60, 90 oder 120 fps) verhindert, und hebt sie wieder an, wenn Luft ist. Senkt sie nie, wenn die CPU die Grenze ist.",
    .appliesDocked = "Gilt, wenn die Konsole in der Station steht.",
    .appliesHandheld = "Gilt, wenn die Konsole im Handheld-Modus ist.",
    .resNow = "3D-Szene jetzt: %ux%u.",
    // Picture tab: colours and effects
    .colours = "Farben und Effekte",
    .exposure = "Belichtung",
    .exposureHelp = "Unter 1 dämpft helle Bereiche (Himmel, Meer)",
    .contrast = "Kontrast",
    .saturation = "Sättigung",
    .gamma = "Gamma",
    .gammaHelp = "Über 1 vertieft Mitteltöne und Schatten, unter 1 hellt sie auf",
    .vibrance = "Dynamik",
    .vibranceHelp = "Macht matte Farben kräftiger und lässt kräftige Farben fast unverändert. 0 %: aus",
    .originalColours = "Originalfarben",
    .vivid = "Kräftig",
    .anisoLabel = "Anisotrope Filterung",
    .anisoOffTip = "Aus, wie das Spiel es zeichnet. Standard.",
    .anisoTip = "Macht schräg gesehene Texturen (der Boden vor dir, Wände entlang eines Weges) scharf, statt sie\n"
        "verschwimmen zu lassen. Kostet GPU-Zeit und kann die Bildrate in den anspruchsvollsten Ansichten "
        "senken\n"
        "(das hohe Gras der Insel Präludien, der Ausguck): gemessen etwa 5 % bei 2x, 15 % bei 4x und 30 % bei "
        "16x;\n"
        "das Dorf und das Meer sind nicht betroffen. Standard: 1x (aus).",
    .shadowLabel = "Schattenkarten",
    .shadowFast = "Schnell",
    .shadowOriginal = "Original (Standard)",
    .shadowHigh = "Hoch",
    .shadowFastTip = "Zeichnet die Schattenkarten in halber Größe: etwa 5-7 % mehr Bilder pro Sekunde in den "
        "anspruchsvollsten\n"
        "Ansichten (das hohe Gras der Insel Präludien, der Ausguck), aber gerade Schattenkanten wirken "
        "welliger.",
    .shadowOriginalTip = "Die Originalgröße der Schattenkarten, wie auf der Wii U. Standard.",
    .shadowHighTip = "Zeichnet die Schattenkarten in doppelter Größe: schärfere Schatten, aber etwa 17-20 % langsamer in "
        "den\n"
        "anspruchsvollsten Ansichten (das hohe Gras der Insel Präludien, der Ausguck) und mehr Speicher.",
    .ao = "Umgebungsverdeckung",
    .aoHelp = "Die weichen dunklen Ecken und Falten, die das Spiel dort hinzufügt, wo Flächen aufeinandertreffen. "
        "Aus: flach\n"
        "gezeichnet und etwa 1 % schneller in den anspruchsvollsten Ansichten (das hohe Gras der Insel "
        "Präludien, der\n"
        "Ausguck); die echten Schatten bleiben. Standard: an.",
    .fxaa = "Kantenglättung (FXAA)",
    .fxaaHelp = "Weichere Kanten in der 3D-Welt; die Anzeige bleibt scharf.\n"
        "Kostet etwas GPU-Zeit (etwa 2 ms pro Bild).",
    .sharpenLabel = "Schärfe:",
    .sharpenOff = "Aus",
    .sharpenLow = "Niedrig",
    .sharpenMedium = "Mittel",
    .sharpenHigh = "Hoch",
    .sharpenOffTip = "Aus, wie das Spiel es zeichnet. Standard.",
    .sharpenTip = "Schärfere Details in der 3D-Welt; die Anzeige bleibt, wie sie ist. Bei jeder Auflösung. Kostet etwas GPU-Zeit (etwa 0,5 ms pro Bild).",
    .upscalerLabel = "Hochskalierung:",
    .upscalerStretch = "Strecken",
    .upscalerStretchTip = "Einfaches Hochskalieren. Nur wenn die 3D-Welt unter 1080p gezeichnet wird (720p, 900p, dynamische Auflösung, das GamePad-Bild).",
    .upscalerFsrTip = "AMD FSR 1: schärfere Kanten, wenn die 3D-Welt unter 1080p gezeichnet wird. Kostet etwa 2,5 ms GPU-Zeit pro Bild. Bei 1080p ohne Wirkung. Passt zu Schärfe.",
    .upscalerSgsrTip = "Snapdragon Game Super Resolution: kantenbewusstes Hochskalieren mit eigener sanfter Schärfung. Standard. Kostet etwa 0,9 ms GPU-Zeit pro Bild. Bei 1080p ohne Wirkung.",
    .bloom = "Leuchten (Bloom)",
    .bloomHelp = "Das Leuchten um den Himmel und helle Orte, wie auf der Wii U.\n"
        "Kostet etwas GPU-Zeit.",
    .blur = "Ferne Unschärfe",
    .blurHelp = "Ferne Orte leicht unscharf, wie auf der Wii U.\n"
        "Kostet etwas GPU-Zeit.",
    // Picture tab: frame rate counter
    .fpsHeading = "Bildratenanzeige",
    .fpsOff = "Aus",
    .fpsRate = "Bildrate",
    .fpsLoad = "Bildrate und Last",
    .fpsOffTip = "Keine Anzeige.",
    .fpsRateTip = "Bilder pro Sekunde, oben links.",
    .fpsLoadTip = "Bilder pro Sekunde plus Last des Render-Threads, Zeichenaufrufe und GPU-Verzögerung.",
    .fpsHelp = "Zeigt die Bilder pro Sekunde in der oberen linken Ecke des Bildes.",
    .clipsHeading = "Videoclips",
    .clips = "Clips mit der Aufnahmetaste aufnehmen",
    .clipsHelp = "Halte die Aufnahmetaste gedrückt, um die letzten 30 Sekunden als Video im Album der Konsole zu speichern.\nBelegt 96 MiB des Spielspeichers, solange es an ist. Standardmäßig aus.",
    .clipsNotApplication = "Nur wenn das Spiel über sein Symbol im HOME-Menü gestartet wird, nicht über das Homebrew-Menü.",
    .clipsOtherTitle = "Über ein anderes Spiel gestartet: Videoclips folgen der Einstellung dieses Spiels.",
    .clipsUnsupported = "Diese Konsole unterstützt keine Videoaufnahme.",
    .clipsFailed = "Die Konsole hat den Videopuffer nicht angenommen: Clips sind aus (Details im Log).",
    .clipsKeptUntilRestart = "Aus ab dem nächsten Start: bis dahin funktionieren Clips weiter und die 96 MiB bleiben belegt.",
    // Video tab: frame rate
    .frameRateHeading = "Bildrate",
    .fps30 = "30 fps (original)",
    .fps30Tip = "Das Spiel wie es war: 30 Logikschritte und 30 gezeichnete Bilder pro Sekunde.",
    .fpsInterp = "60-fps-Interpolation",
    .fpsInterpTip = "Die Spiellogik bleibt bei 30 Schritten pro Sekunde, dazwischen wird ein gemischtes Bild gezeichnet.",
    .fpsTrue60 = "Echte 60 (experimentell)",
    .fpsTrue60Tip = "Lässt die Spiellogik selbst mit 60 Schritten pro Sekunde laufen, wofür das Spiel nicht gemacht wurde.",
    .fpsModesHelp = "Wird gespeichert; gilt ab dem nächsten Start.",
    .keepSpeed = "Spieltempo halten",
    .keepSpeedHelp = "Wenn die Konsole keine 60 Bilder pro Sekunde zeichnen kann, werden Zwischenbilder übersprungen, statt das\n"
        "ganze Spiel zu verlangsamen: Die Logik behält ihre 30 Schritte pro Sekunde. Aus: Jedes Zwischenbild wird\n"
        "gezeichnet und das Spiel läuft langsamer als Echtzeit. Nicht gespeichert: beim nächsten Start bei 120 fps an und bei 60 aus.",
    .drawnLately = "Zuletzt gezeichnete Zwischenbilder: %.0f%%",
    // Controls tab
    .rumbleHeading = "Vibration",
    .rumble = "Vibration",
    .rumbleHelp = "Die Joy-Con oder der Pro Controller vibrieren, wenn das Spiel es verlangt, wie die\n"
        "Wii-U-Controller. Aus: Die Motoren bleiben still.",
    .gyroHeading = "Gyro-Zielen",
    .gyroAim = "Mit dem Gyroskop des Controllers zielen",
    .gyroAimHelp = "Das Zielen in der Ich-Perspektive (Bogen, Enterhaken, Bumerang, Fernrohr, Piktobox, Greifhaken)\n"
        "folgt den Joy-Con, dem Pro Controller oder der Konsole im Handheld-Modus, wie mit dem Wii U "
        "GamePad.\n"
        "Die Gyro-Option des Spiels gilt weiterhin, und das Spiel ignoriert die Bewegung, solange der\n"
        "rechte Stick gedrückt wird.",
    .turnBy = "Links/rechts drehen per",
    .axisPlayer = "Spielerraum",
    .axisYaw = "Gieren",
    .axisRoll = "Rollen",
    .axisHelp = "Spielerraum: den Controller um die echte Senkrechte nach links oder rechts drehen, egal wie du ihn "
        "hältst\n"
        "(empfohlen). Gieren: ihn um seine eigene Hochachse drehen (als läge er flach). Rollen: ihn wie ein "
        "Lenkrad\n"
        "zur Seite neigen. Die Oberseite nach oben oder unten kippen schaut immer nach oben oder unten.",
    .sensX = "Empfindlichkeit links/rechts",
    .sensY = "Empfindlichkeit oben/unten",
    .invert = "Umkehren",
    .defaultSens = "Standardempfindlichkeit",
    .recalibrate = "Jetzt neu kalibrieren",
    .recalibrateHelp = "Neu kalibrieren, wenn die Ansicht wandert, obwohl der Controller ruht, dann ihn eine Sekunde "
        "ablegen:\n"
        "Der Versatz des Gyroskops wird neu gelernt.",
    .gyroReceiving = "Bewegung wird empfangen.",
    .gyroCalibrating = "Bewegung wird empfangen; Kalibrierung (lege den Controller eine Sekunde ab).",
    .gyroNoMotion = "Ein Controller mit Gyroskop ist verbunden, noch keine Bewegung.",
    .gyroNone = "Kein verbundener Controller hat ein Gyroskop.",
    .gyroOff = "Gyroskop aus.",
    .gyroStick = " Der rechte Stick ist gedrückt: Das Spiel ignoriert das Gyroskop, bis er losgelassen wird.",
    .menuHeading = "Menü",
    .menuNote = "Minus eine halbe Sekunde halten öffnet dieses Menü (kurz Minus geht ans Spiel: im Einzelbildschirm die "
        "Karte); B oder Minus schließt es.\n"
        "L / R wechseln den Reiter; Plus öffnet Kurzbefehle: Y Nachtmodus, A startet das Spiel neu, Plus beendet es "
        "(beide nach 1,5 s), B geht zurück.",
    // Dev tab: what a player sees before ticking the box
    .devWarn = "Tests und Diagnosen für Entwickler. Nichts hier wird zum Spielen gebraucht.",
    .devShow = "Entwickleroptionen anzeigen",
    .devShowHelp = "Zeigt unten die Tests und Diagnosen (Debug-Server, A/B-Schalter, Aufnahmen). Standardmäßig aus.\n"
        "Ein bereits laufender Debug-Server läuft weiter, ob dies angehakt ist oder nicht.",
    // Dev tab > Updates (update_notice_switch.h)
    .updateHeading = "Updates",
    .updateCheck = "Beim Start nach Updates suchen",
    .updateCheckHelp = "Fragt beim Start still bei GitHub nach, ob eine neue WWHD-Version erschienen ist, und zeigt die "
        "Antwort hier an (braucht Internet; das Spiel wartet nie). Es wird nichts heruntergeladen: zum "
        "Aktualisieren die neue Version herunterladen und setup.bat erneut ausführen.",
    .updateNotice = "SwitchWakerHD %s ist erschienen (du hast %s): starte den Installer und wähle Update; deine Spielstände "
        "bleiben.",
    .updateNewer = "%s ist erschienen (du hast %s). Lade sie von GitHub, führe setup.bat erneut aus und kopiere die neue "
        "wwhd.nro: Spielstände, Einstellungen und kompilierte Grafik bleiben.",
    .updateCurrent = "Aktuell (%s).",
    .updateChecking = "Suche...",
    .updateFailed = "Prüfung fehlgeschlagen: %s.",
    .updateDevBuild = "Entwicklerversion: sucht nicht nach Updates.",
    .updateOff = "Aus.",
};

const MenuTexts kMenuItalian = {
    // Warp tab
    .warpWarning = "Attenzione: teletrasportarsi può rompere la storia. Andare in un luogo prima che il gioco ci arrivi "
        "può bloccarne gli eventi o metterli in disordine, e il gioco può salvarlo. Provalo su una copia del "
        "tuo salvataggio.",
    .warpUnlock = "Ho capito, mostra le destinazioni",
    .warpNowIn = "Ora in: %.8s%s",
    .warpPending = "   (un teletrasporto attende un salvataggio caricato o il cambio di scena in corso)",
    .warpMain = "Luoghi principali",
    .warpAll = "Tutte le zone",
    .warpRoomPoint = "%s  (stanza %d, punto %d)",
    // Picture tab: resolution
    .resolution = "Risoluzione",
    .handheld = "Portatile",
    .docked = "Nella base",
    .active = "  (attivo)",
    .modeHelp = "Ogni modalità conserva la propria risoluzione 3D e dinamica;\n"
        "si applicano da sole quando la console viene messa nella base o tolta.\n"
        "La scena 3D viene disegnata alla dimensione scelta; l'immagine sullo schermo è sempre 1920x1080.",
    .dynamicRes = "Risoluzione dinamica",
    .dynamicResHelp = "Solo a 900p e 1080p. Abbassa la risoluzione 3D, mai sotto 720p, quando è solo la GPU a impedire il frame rate successivo (60, 90 o 120 fps), e la rialza quando c'è margine. Non la abbassa mai se il limite è la CPU.",
    .appliesDocked = "Si applica quando la console è nella base.",
    .appliesHandheld = "Si applica quando la console è in modalità portatile.",
    .resNow = "Scena 3D ora: %ux%u.",
    // Picture tab: colours and effects
    .colours = "Colori ed effetti",
    .exposure = "Esposizione",
    .exposureHelp = "Sotto 1 attenua le zone luminose (cielo, mare)",
    .contrast = "Contrasto",
    .saturation = "Saturazione",
    .gamma = "Gamma",
    .gammaHelp = "Sopra 1 scurisce i toni medi e le ombre, sotto 1 li schiarisce",
    .vibrance = "Vividezza",
    .vibranceHelp = "Ravviva i colori spenti e lascia quasi invariati quelli già vivaci. 0%: disattivato",
    .originalColours = "Colori originali",
    .vivid = "Vivaci",
    .anisoLabel = "Filtro anisotropico",
    .anisoOffTip = "Disattivato, come lo disegna il gioco. Predefinito.",
    .anisoTip = "Rende più nitide le texture viste di sbieco (il terreno davanti, i muri lungo un sentiero) invece "
        "di\n"
        "lasciarle sfocate. Costa tempo di GPU e può abbassare gli fps nelle visuali più pesanti (l'erba "
        "alta\n"
        "dell'Isola Primula, la torre di vedetta): misurato circa il 5% a 2x, il 15% a 4x e il 30% a 16x "
        "lì;\n"
        "il villaggio e il mare non ne risentono. Predefinito: 1x (disattivato).",
    .shadowLabel = "Mappe delle ombre",
    .shadowFast = "Veloce",
    .shadowOriginal = "Originale (predefinito)",
    .shadowHigh = "Alto",
    .shadowFastTip = "Disegna le mappe delle ombre a metà dimensione: circa il 5-7% di fps in più nelle visuali più "
        "pesanti\n"
        "(l'erba alta dell'Isola Primula, la torre di vedetta), ma i bordi dritti delle ombre sono più "
        "ondulati.",
    .shadowOriginalTip = "La dimensione originale delle mappe delle ombre, come su Wii U. Predefinito.",
    .shadowHighTip = "Disegna le mappe delle ombre al doppio della dimensione: ombre più nitide, ma circa il 17-20% più "
        "lento nelle\n"
        "visuali più pesanti (l'erba alta dell'Isola Primula, la torre di vedetta) e più memoria.",
    .ao = "Occlusione ambientale",
    .aoHelp = "Gli angoli e le pieghe leggermente scuri che il gioco aggiunge dove le superfici si incontrano. "
        "Disattivata, sono\n"
        "piatti ed è circa l'1% più veloce nelle visuali più pesanti (l'erba alta dell'Isola Primula, la "
        "torre di\n"
        "vedetta); le ombre vere restano. Predefinito: attivata.",
    .fxaa = "Smussatura dei bordi (FXAA)",
    .fxaaHelp = "Bordi più morbidi nel mondo 3D; l'interfaccia resta nitida.\n"
        "Costa un po' di tempo di GPU (circa 2 ms per fotogramma).",
    .sharpenLabel = "Nitidezza:",
    .sharpenOff = "Disattivata",
    .sharpenLow = "Bassa",
    .sharpenMedium = "Media",
    .sharpenHigh = "Alta",
    .sharpenOffTip = "Disattivata, come lo disegna il gioco. Predefinito.",
    .sharpenTip = "Dettagli più nitidi nel mondo 3D; l'interfaccia non cambia. A ogni risoluzione. Costa un po' di tempo di GPU (circa 0,5 ms per fotogramma).",
    .upscalerLabel = "Upscaling:",
    .upscalerStretch = "Allunga",
    .upscalerStretchTip = "Ingrandimento semplice. Solo quando il mondo 3D è disegnato sotto 1080p (720p, 900p, risoluzione dinamica, l'immagine del GamePad).",
    .upscalerFsrTip = "AMD FSR 1: bordi più nitidi quando il mondo 3D è disegnato sotto 1080p. Costa circa 2,5 ms di GPU per fotogramma. Nessun effetto a 1080p. Si abbina a Nitidezza.",
    .upscalerSgsrTip = "Snapdragon Game Super Resolution: un upscaling che segue i bordi, con una propria nitidezza leggera. Predefinito. Costa circa 0,9 ms di GPU per fotogramma. Nessun effetto a 1080p.",
    .bloom = "Bagliore (bloom)",
    .bloomHelp = "Il bagliore intorno al cielo e ai luoghi luminosi, come su Wii U.\n"
        "Costa un po' di tempo di GPU.",
    .blur = "Sfocatura in lontananza",
    .blurHelp = "I luoghi lontani leggermente sfocati, come su Wii U.\n"
        "Costa un po' di tempo di GPU.",
    // Picture tab: frame rate counter
    .fpsHeading = "Contatore di fps",
    .fpsOff = "No",
    .fpsRate = "Fps",
    .fpsLoad = "Fps e carico",
    .fpsOffTip = "Nessun contatore.",
    .fpsRateTip = "Fotogrammi al secondo, in alto a sinistra.",
    .fpsLoadTip = "Fotogrammi al secondo più il carico del thread di rendering, le chiamate di disegno e il ritardo "
        "della GPU.",
    .fpsHelp = "Mostra i fotogrammi al secondo nell'angolo in alto a sinistra dell'immagine.",
    .clipsHeading = "Clip video",
    .clips = "Registra clip con il tasto di cattura",
    .clipsHelp = "Tieni premuto il tasto di cattura per salvare gli ultimi 30 secondi come video nell'album della console.\nUsa 96 MiB della memoria del gioco finché è attivo. Disattivato per impostazione predefinita.",
    .clipsNotApplication = "Solo se il gioco viene avviato dalla sua icona nel menu HOME, non dall'Homebrew Menu.",
    .clipsOtherTitle = "Avviato tramite un altro gioco: le clip video seguono l'impostazione di quel gioco.",
    .clipsUnsupported = "Questa console non supporta la registrazione video.",
    .clipsFailed = "La console non ha accettato il buffer video: le clip sono disattivate (dettagli nel log).",
    .clipsKeptUntilRestart = "Disattivato dal prossimo avvio: fino ad allora le clip funzionano ancora e i 96 MiB restano in uso.",
    // Video tab: frame rate
    .frameRateHeading = "Frequenza dei fotogrammi",
    .fps30 = "30 fps (originale)",
    .fps30Tip = "Il gioco com'era: 30 passi di logica e 30 fotogrammi disegnati al secondo.",
    .fpsInterp = "Interpolazione a 60 fps",
    .fpsInterpTip = "La logica del gioco resta a 30 passi al secondo e tra un passo e l'altro si disegna un fotogramma fuso.",
    .fpsTrue60 = "60 reali (sperimentale)",
    .fpsTrue60Tip = "Esegue la logica stessa del gioco a 60 passi al secondo, cosa per cui il gioco non è stato fatto.",
    .fpsModesHelp = "Salvato; ha effetto al prossimo avvio.",
    .keepSpeed = "Mantieni la velocità del gioco",
    .keepSpeedHelp = "Quando la console non riesce a disegnare 60 fotogrammi al secondo, salta i fotogrammi intermedi invece di\n"
        "rallentare tutto il gioco: la logica mantiene i suoi 30 passi al secondo. Disattivato: ogni fotogramma intermedio\n"
        "viene disegnato e il gioco va più lento del tempo reale. Non salvato: al prossimo avvio è attivo a 120 fps e disattivato a 60.",
    .drawnLately = "Fotogrammi intermedi disegnati di recente: %.0f%%",
    // Controls tab
    .rumbleHeading = "Vibrazione",
    .rumble = "Vibrazione",
    .rumbleHelp = "I Joy-Con o il controller Pro vibrano quando il gioco lo chiede, come i controller\n"
        "Wii U. Disattivato, i motori restano fermi.",
    .gyroHeading = "Mira giroscopica",
    .gyroAim = "Mira con il giroscopio del controller",
    .gyroAimHelp = "La mira in prima persona (arco, rampino, boomerang, cannocchiale, Pictobox, uncino) segue\n"
        "i Joy-Con, il controller Pro o la console in modalità portatile, come con il GamePad Wii U.\n"
        "L'opzione Giroscopio del gioco vale ancora, e il gioco ignora il movimento mentre\n"
        "lo stick destro è spinto.",
    .turnBy = "Girare a sinistra/destra con",
    .axisPlayer = "Spazio del giocatore",
    .axisYaw = "Imbardata",
    .axisRoll = "Rollio",
    .axisHelp = "Spazio del giocatore: girare il controller a sinistra o a destra attorno alla verticale reale, "
        "comunque lo tieni\n"
        "(consigliato). Imbardata: girarlo attorno al proprio asse verticale (come se fosse appoggiato). "
        "Rollio: inclinarlo\n"
        "de lato come un volante. Inclinare la parte alta in su o in giù guarda sempre in su o in giù.",
    .sensX = "Sensibilità sinistra/destra",
    .sensY = "Sensibilità su/giù",
    .invert = "Inverti",
    .defaultSens = "Sensibilità predefinita",
    .recalibrate = "Ricalibra ora",
    .recalibrateHelp = "Ricalibra se la visuale scorre con il controller fermo, poi appoggialo per un secondo:\n"
        "lo scostamento del giroscopio viene appreso di nuovo.",
    .gyroReceiving = "Movimento ricevuto.",
    .gyroCalibrating = "Movimento ricevuto; calibrazione (tieni fermo il controller per un secondo).",
    .gyroNoMotion = "Un controller con giroscopio è collegato, ancora nessun movimento.",
    .gyroNone = "Nessun controller collegato ha un giroscopio.",
    .gyroOff = "Giroscopio disattivato.",
    .gyroStick = " Lo stick destro è spinto: il gioco ignora il giroscopio finché non viene rilasciato.",
    .menuHeading = "Menu",
    .menuNote = "Tenere premuto Meno per mezzo secondo apre questo menu (una pressione breve di Meno va al gioco: la "
        "mappa nello schermo unico); B o Meno lo chiude.\n"
        "L / R cambiano scheda; Più apre Scorciatoie: Y modalità notte, A riavvia il gioco, Più esce (questi due dopo "
        "1,5 s), B torna indietro.",
    // Dev tab: what a player sees before ticking the box
    .devWarn = "Test e diagnostica per sviluppatori. Niente qui serve per giocare.",
    .devShow = "Mostra le opzioni sviluppatore",
    .devShowHelp = "Mostra qui sotto test e diagnostica (server di debug, interruttori A/B, catture). Disattivato per "
        "impostazione predefinita.\n"
        "Un server di debug già avviato continua a funzionare, che la casella sia spuntata o no.",
    // Dev tab > Updates (update_notice_switch.h)
    .updateHeading = "Aggiornamenti",
    .updateCheck = "Cerca aggiornamenti all'avvio",
    .updateCheckHelp = "All'avvio chiede in silenzio a GitHub se è uscita una nuova versione di WWHD e mostra la risposta "
        "qui (serve Internet; il gioco non aspetta mai). Non scarica nulla: per aggiornare, scarica la nuova "
        "versione e riesegui setup.bat.",
    .updateNotice = "È uscito SwitchWakerHD %s (hai la %s): apri l'installer e scegli Update; i salvataggi restano.",
    .updateNewer = "È uscita la %s (hai la %s). Scaricala da GitHub, riesegui setup.bat e copia il nuovo wwhd.nro: "
        "salvataggi, impostazioni e grafica compilata restano.",
    .updateCurrent = "Aggiornato (%s).",
    .updateChecking = "Ricerca...",
    .updateFailed = "Impossibile controllare: %s.",
    .updateDevBuild = "Versione di sviluppo: non cerca aggiornamenti.",
    .updateOff = "Disattivato.",
};

const MenuTexts kMenuPortuguese = {
    // Warp tab
    .warpWarning = "Atenção: viajar pode quebrar a história. Ir a um lugar antes de o jogo chegar lá pode deixar os "
        "eventos desse lugar travados ou fora de ordem, e o jogo pode salvar isso. Teste com uma cópia do seu "
        "salvamento.",
    .warpUnlock = "Entendi, mostrar os destinos",
    .warpNowIn = "Agora em: %.8s%s",
    .warpPending = "   (uma viagem espera um salvamento carregado ou o fim da troca de cena atual)",
    .warpMain = "Lugares principais",
    .warpAll = "Todas as áreas",
    .warpRoomPoint = "%s  (sala %d, ponto %d)",
    // Picture tab: resolution
    .resolution = "Resolução",
    .handheld = "Portátil",
    .docked = "Modo TV",
    .active = "  (ativo)",
    .modeHelp = "Cada modo guarda sua própria resolução 3D e sua resolução dinâmica;\n"
        "elas são aplicadas sozinhas quando o console é colocado na base ou retirado dela.\n"
        "A cena 3D é desenhada no tamanho escolhido; a imagem na tela é sempre 1920x1080.",
    .dynamicRes = "Resolução dinâmica",
    .dynamicResHelp = "Só em 900p e 1080p. Reduz a resolução 3D, nunca abaixo de 720p, quando só a GPU impede a taxa de quadros seguinte (60, 90 ou 120 fps), e aumenta de novo quando há folga. Nunca a reduz quando o limite é a CPU.",
    .appliesDocked = "Aplicada quando o console está na base (modo TV).",
    .appliesHandheld = "Aplicada quando o console está no modo portátil.",
    .resNow = "Cena 3D agora: %ux%u.",
    // Picture tab: colours and effects
    .colours = "Cores e efeitos",
    .exposure = "Exposição",
    .exposureHelp = "Abaixo de 1 suaviza as áreas claras (céu, mar)",
    .contrast = "Contraste",
    .saturation = "Saturação",
    .gamma = "Gama",
    .gammaHelp = "Acima de 1 escurece os tons médios e as sombras; abaixo de 1 os clareia",
    .vibrance = "Vibração",
    .vibranceHelp = "Aviva as cores apagadas e deixa as cores fortes quase como estão. 0%: desligado",
    .originalColours = "Cores originais",
    .vivid = "Vívidas",
    .anisoLabel = "Filtragem anisotrópica",
    .anisoOffTip = "Desativada, como o jogo desenha. Padrão.",
    .anisoTip = "Deixa mais nítidas as texturas vistas em ângulo (o chão à frente, as paredes ao longo de um caminho) "
        "em vez de\n"
        "deixá-las borradas. Custa tempo de GPU, o que pode baixar os fps nas cenas mais pesadas (o capim alto\n"
        "de Outset, o mirante): medido cerca de 5% em 2x, 15% em 4x e 30% em 16x ali; a vila\n"
        "e o mar não são afetados. Padrão: 1x (desativada).",
    .shadowLabel = "Mapas de sombra",
    .shadowFast = "Rápido",
    .shadowOriginal = "Original (padrão)",
    .shadowHigh = "Alto",
    .shadowFastTip = "Desenha os mapas de sombra com metade do tamanho: cerca de 5-7% mais fps nas cenas mais pesadas\n"
        "(o capim alto de Outset, o mirante), mas as bordas retas das sombras ficam mais onduladas.",
    .shadowOriginalTip = "O tamanho de mapa de sombra do próprio jogo, como no Wii U. Padrão.",
    .shadowHighTip = "Desenha os mapas de sombra com o dobro do tamanho: sombras mais nítidas, mas cerca de 17-20% mais "
        "lento nas cenas\n"
        "mais pesadas (o capim alto de Outset, o mirante) e mais memória.",
    .ao = "Oclusão de ambiente",
    .aoHelp = "Os cantos e dobras suavemente escuros que o jogo adiciona onde as superfícies se encontram. Desativada, "
        "desenha tudo plano e fica cerca de 1%\n"
        "mais rápido nas cenas mais pesadas (o capim alto de Outset, o mirante); as sombras reais continuam. "
        "Padrão: ativada.",
    .fxaa = "Suavização de bordas (FXAA)",
    .fxaaHelp = "Bordas mais suaves no mundo 3D; o HUD continua nítido.\n"
        "Custa um pouco de tempo de GPU (cerca de 2 ms por quadro).",
    .sharpenLabel = "Nitidez:",
    .sharpenOff = "Desativada",
    .sharpenLow = "Baixa",
    .sharpenMedium = "Média",
    .sharpenHigh = "Alta",
    .sharpenOffTip = "Desativada, como o jogo desenha. Padrão.",
    .sharpenTip = "Detalhes mais nítidos no mundo 3D; o HUD não muda. Em qualquer resolução. Custa um pouco de tempo de GPU (cerca de 0,5 ms por quadro).",
    .upscalerLabel = "Upscale:",
    .upscalerStretch = "Esticar",
    .upscalerStretchTip = "Ampliação simples. Só quando o mundo 3D é desenhado abaixo de 1080p (720p, 900p, resolução dinâmica, a imagem do GamePad).",
    .upscalerFsrTip = "AMD FSR 1: bordas mais nítidas quando o mundo 3D é desenhado abaixo de 1080p. Custa cerca de 2,5 ms de GPU por quadro. Sem efeito em 1080p. Combina com Nitidez.",
    .upscalerSgsrTip = "Snapdragon Game Super Resolution: um upscale que respeita as bordas, com nitidez leve própria. Padrão. Custa cerca de 0,9 ms de GPU por quadro. Sem efeito em 1080p.",
    .bloom = "Brilho (bloom)",
    .bloomHelp = "O brilho em volta do céu e dos lugares claros, como no Wii U.\n"
        "Custa um pouco de tempo de GPU.",
    .blur = "Desfoque à distância",
    .blurHelp = "Lugares distantes levemente fora de foco, como no Wii U.\n"
        "Custa um pouco de tempo de GPU.",
    // Picture tab: frame rate counter
    .fpsHeading = "Contador de fps",
    .fpsOff = "Desligado",
    .fpsRate = "Fps",
    .fpsLoad = "Fps e carga",
    .fpsOffTip = "Sem contador.",
    .fpsRateTip = "Quadros por segundo, no canto superior esquerdo.",
    .fpsLoadTip = "Quadros por segundo mais a carga da thread de renderização, as chamadas de desenho e o atraso da "
        "GPU.",
    .fpsHelp = "Mostra os quadros por segundo no canto superior esquerdo da imagem.",
    .clipsHeading = "Clipes de vídeo",
    .clips = "Gravar clipes com o botão Capturar",
    .clipsHelp = "Segure o botão Capturar para salvar os últimos 30 segundos como vídeo no álbum do console.\nUsa 96 MiB da memória do jogo enquanto está ativado. Desativado por padrão.",
    .clipsNotApplication = "Só quando o jogo é aberto pelo ícone no menu HOME, não pelo Homebrew Menu.",
    .clipsOtherTitle = "Aberto por meio de outro jogo: os clipes de vídeo seguem a configuração desse jogo.",
    .clipsUnsupported = "Este console não suporta gravação de vídeo.",
    .clipsFailed = "O console não aceitou o buffer de vídeo: os clipes estão desativados (detalhes no log).",
    .clipsKeptUntilRestart = "Desativado a partir da próxima inicialização: até lá os clipes continuam funcionando e os 96 MiB continuam em uso.",
    // Video tab: frame rate
    .frameRateHeading = "Taxa de quadros",
    .fps30 = "30 fps (original)",
    .fps30Tip = "O jogo como era: 30 passos de lógica e 30 quadros desenhados por segundo.",
    .fpsInterp = "Interpolação a 60 fps",
    .fpsInterpTip = "A lógica do jogo continua a 30 passos por segundo e um quadro mesclado é desenhado entre eles.",
    .fpsTrue60 = "60 reais (experimental)",
    .fpsTrue60Tip = "Roda a própria lógica do jogo a 60 passos por segundo, algo para o qual o jogo não foi feito.",
    .fpsModesHelp = "É salvo; vale a partir da próxima inicialização.",
    .keepSpeed = "Manter a velocidade do jogo",
    .keepSpeedHelp = "Quando o console não consegue desenhar 60 quadros por segundo, pula quadros intermediários em vez de deixar\n"
        "o jogo inteiro mais lento: a lógica mantém seus 30 passos por segundo. Desativado: todos os quadros\n"
        "intermediários são desenhados e o jogo fica mais lento que o tempo real. Não é salvo: na próxima inicialização fica ativado a 120 fps e desativado a 60.",
    .drawnLately = "Quadros intermediários desenhados recentemente: %.0f%%",
    // Controls tab
    .rumbleHeading = "Vibração",
    .rumble = "Vibração",
    .rumbleHelp = "Os Joy-Con ou o Pro Controller vibram quando o jogo pede, como os controles do Wii U.\n"
        "Desativada, os motores ficam parados.",
    .gyroHeading = "Mira por giroscópio",
    .gyroAim = "Mirar com o giroscópio do controle",
    .gyroAimHelp = "A mira em primeira pessoa (arco, hookshot, bumerangue, luneta, Picto Box, gancho) acompanha\n"
        "os Joy-Con, o Pro Controller ou o console no modo portátil, como com o Wii U GamePad.\n"
        "A opção Options > Gyro do próprio jogo continua valendo, e o jogo ignora o movimento enquanto\n"
        "o direcional analógico direito estiver inclinado.",
    .turnBy = "Virar para esquerda/direita por",
    .axisPlayer = "Espaço do jogador",
    .axisYaw = "Guinada",
    .axisRoll = "Rolagem",
    .axisHelp = "Espaço do jogador: girar o controle para a esquerda ou direita em torno da vertical real, não importa "
        "como você o segure\n"
        "(recomendado). Guinada: girá-lo em torno do próprio eixo vertical (como se estivesse deitado). "
        "Rolagem: incliná-lo\n"
        "para o lado como um volante. Inclinar a parte de cima para cima ou para baixo sempre olha para cima "
        "ou para baixo.",
    .sensX = "Sensibilidade esquerda/direita",
    .sensY = "Sensibilidade cima/baixo",
    .invert = "Inverter",
    .defaultSens = "Sensibilidade padrão",
    .recalibrate = "Recalibrar agora",
    .recalibrateHelp = "Recalibre se a visão se desloca com o controle parado, depois deixe-o apoiado por um segundo:\n"
        "o giroscópio aprende de novo o seu desvio.",
    .gyroReceiving = "Recebendo movimento.",
    .gyroCalibrating = "Recebendo movimento; calibrando (deixe o controle parado por um segundo).",
    .gyroNoMotion = "Um controle com giroscópio está conectado; ainda sem movimento.",
    .gyroNone = "Nenhum controle conectado tem giroscópio.",
    .gyroOff = "Giroscópio desativado.",
    .gyroStick = " O direcional analógico direito está inclinado: o jogo ignora o giroscópio até você soltá-lo.",
    .menuHeading = "Menu",
    .menuNote = "Segurar Menos por meio segundo abre este menu (um toque curto em Menos vai para o jogo: o mapa na "
        "tela única); B ou Menos o fecham.\n"
        "L / R trocam de aba; Mais abre Atalhos: Y modo noturno, A reinicia o jogo, Mais sai (esses dois após 1,5 s), "
        "B volta.",
    // Dev tab: what a player sees before ticking the box
    .devWarn = "Testes e diagnósticos para desenvolvedores. Nada aqui é necessário para jogar.",
    .devShow = "Mostrar opções de desenvolvedor",
    .devShowHelp = "Mostra os testes e diagnósticos abaixo (servidor de depuração, chaves A/B, capturas). Desativado por "
        "padrão.\n"
        "Um servidor de depuração que já esteja rodando continua rodando, marcado ou não.",
    // Dev tab > Updates (update_notice_switch.h)
    .updateHeading = "Atualizações",
    .updateCheck = "Procurar atualizações ao iniciar",
    .updateCheckHelp = "Ao iniciar, pergunta discretamente ao GitHub se saiu uma versão nova do WWHD e mostra a resposta "
        "aqui (precisa de internet; nunca atrasa o jogo). Nada é baixado: para atualizar, baixe a versão nova "
        "e rode o setup.bat de novo.",
    .updateNotice = "Saiu o SwitchWakerHD %s (você tem a %s): abra o instalador e escolha Atualizar; seus salvamentos ficam.",
    .updateNewer = "Saiu a %s (você tem a %s). Baixe do GitHub, rode o setup.bat de novo e copie o wwhd.nro novo: "
        "seus salvamentos, configurações e gráficos compilados ficam.",
    .updateCurrent = "Atualizado (%s).",
    .updateChecking = "Procurando...",
    .updateFailed = "Não foi possível verificar: %s.",
    .updateDevBuild = "Versão de desenvolvimento: não procura atualizações.",
    .updateOff = "Desativado.",
};

// the game's language code (1 en, 2 fr, 3 de, 4 it, 5 es, 9 Brazilian Portuguese with its fan translation installed
// (fan_translation.h); others as English)
long language() {
    std::string saved;
    long code = -1;
    if (hostui::get("language", saved) && !saved.empty()) code = strtol(saved.c_str(), nullptr, 10);
    if (code < 0 && fan_translation::present()) code = fan_translation::kLanguage;  // chosen in the installer
    if (code < 0) {
        // the console's language (console_language.h): these texts have French, German, Italian, Spanish, else English
        const int sys = system_language();
        code = sys >= 2 && sys <= 5 ? sys : sys < 0 ? -1 : 1;
    }
    return code;
}

const Texts* choose() {
    switch (language()) {
    case 2: return &kFrench;
    case 3: return &kGerman;
    case 4: return &kItalian;
    case 5: return &kSpanish;
    case fan_translation::kLanguage: return fan_translation::present() ? &kPortuguese : &kEnglish;
    default: return &kEnglish;
    }
}
const MenuTexts* choose_menu() {
    switch (language()) {
    case 2: return &kMenuFrench;
    case 3: return &kMenuGerman;
    case 4: return &kMenuItalian;
    case 5: return &kMenuSpanish;
    case fan_translation::kLanguage: return fan_translation::present() ? &kMenuPortuguese : &kMenuEnglish;
    default: return &kMenuEnglish;
    }
}

}  // namespace

long language_code() { return language(); }

const Texts& tx() {
    static const Texts* t = choose();
    return *t;
}

const MenuTexts& menu() {
    // every field is a const char*: one a language leaves out (nullptr) is the English one
    static_assert(sizeof(MenuTexts) % sizeof(const char*) == 0, "MenuTexts holds only const char* fields");
    static const MenuTexts m = [] {
        MenuTexts out = *choose_menu();
        auto* dst = reinterpret_cast<const char**>(&out);
        auto* en = reinterpret_cast<const char* const*>(&kMenuEnglish);
        for (size_t i = 0; i < sizeof out / sizeof(const char*); i++)
            if (!dst[i]) dst[i] = en[i];
        return out;
    }();
    return m;
}

std::string to_console(const std::string& s) {
    // code page 437's accented letters
    static const struct { uint32_t cp; char c; } kMap[] = {
        {0xE1, char(0xA0)}, {0xE9, char(0x82)}, {0xED, char(0xA1)}, {0xF3, char(0xA2)}, {0xFA, char(0xA3)},
        {0xF1, char(0xA4)}, {0xD1, char(0xA5)}, {0xFC, char(0x81)}, {0xDC, char(0x9A)}, {0xE7, char(0x87)},
        {0xC7, char(0x80)}, {0xE0, char(0x85)}, {0xE8, char(0x8A)}, {0xEC, char(0x8D)}, {0xF2, char(0x95)},
        {0xF9, char(0x97)}, {0xE2, char(0x83)}, {0xEA, char(0x88)}, {0xEE, char(0x8C)}, {0xF4, char(0x93)},
        {0xFB, char(0x96)}, {0xE4, char(0x84)}, {0xC4, char(0x8E)}, {0xF6, char(0x94)}, {0xD6, char(0x99)},
        {0xDF, char(0xE1)}, {0xEB, char(0x89)}, {0xEF, char(0x8B)}, {0xC9, char(0x90)}, {0xBF, char(0xA8)},
        {0xA1, char(0xAD)}, {0xAB, char(0xAE)}, {0xBB, char(0xAF)}, {0xC0, 'A'}, {0xC8, 'E'}, {0xCA, 'E'},
        // Portuguese letters the code page lacks: their base letter
        {0xE3, 'a'}, {0xF5, 'o'}, {0xC3, 'A'}, {0xD5, 'O'}, {0xC1, 'A'}, {0xC2, 'A'}, {0xCD, 'I'}, {0xD3, 'O'},
        {0xD4, 'O'}, {0xDA, 'U'},
    };
    std::string out;
    for (size_t i = 0; i < s.size();) {
        const uint8_t b = uint8_t(s[i]);
        if (b < 0x80) { out += char(b); i++; continue; }
        uint32_t cp = 0;
        size_t n = 1;
        if ((b & 0xE0) == 0xC0 && i + 1 < s.size()) cp = (b & 0x1F) << 6 | (uint8_t(s[i + 1]) & 0x3F), n = 2;
        else if ((b & 0xF0) == 0xE0 && i + 2 < s.size()) cp = 0x10000, n = 3;  // (none of ours: '?')
        else if ((b & 0xF8) == 0xF0) cp = 0x10000, n = 4;
        char c = '?';
        for (const auto& m : kMap)
            if (m.cp == cp) c = m.c;
        out += c;
        i += n;
    }
    return out;
}

}  // namespace ui_text
