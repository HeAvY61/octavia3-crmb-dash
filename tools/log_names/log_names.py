"""The names the board writes into its files: Romanian up to V13.9, English from V13.10 on.

One table, used three times: to rename the program, to write the table of the documentation
and to prove that nothing else changed (compare.py). Order, number and units of the columns
are the same; only the words differ.

  python log_names.py            the table, as Markdown
  python log_names.py pairs      old<TAB>new, the longest first: for Tools/Compare_OBD (NAMES=<file>)
"""
import re

# ---- The log of values (LOG/<date>_<time>.CSV): column names --------------------------------
COLUMNS = [
    ("data", "date"), ("ora", "time"),
    ("turatie_rpm", "engine_rpm"), ("viteza_kmh", "speed_kmh"), ("sarcina_motor_pct", "engine_load_pct"),
    ("lichid_racire_C", "coolant_C"), ("presiune_admisie_kPa", "intake_pressure_kPa"), ("aer_admisie_C", "intake_air_C"),
    ("presiune_ambientala_kPa", "ambient_pressure_kPa"), ("tensiune_ecu_V", "ecu_voltage_V"), ("ulei_motor_C", "engine_oil_C"),
    ("erori_motor_nr", "engine_fault_count"), ("cuplu_pct", "torque_pct"), ("cuplu_referinta_Nm", "reference_torque_Nm"),
    ("funingine_calculata_g", "soot_calculated_g"), ("funingine_masurata_g", "soot_measured_g"),
    ("cenusa_volum_l", "ash_volume_l"), ("cenusa_masa_g", "ash_mass_g"), ("presiune_dpf_hPa", "dpf_pressure_hPa"),
    ("offset_presiune_dpf_hPa", "dpf_pressure_offset_hPa"), ("distanta_regenerare_km", "distance_since_regen_km"),
    ("blocare_regenerare_cod", "regen_lock_code"), ("ulei_motor_22_11BE_C", "engine_oil_22_11BE_C"),
    ("nivel_dpf", "dpf_level"), ("motiv_dpf", "dpf_reason"), ("parametri_lipsa", "missing_parameters"),
    ("surse_neconfirmate", "unconfirmed_sources"), ("cadre_can", "can_frames"), ("erori_can", "can_errors"),
    ("cereri_obd", "obd_requests"), ("raspunsuri_obd", "obd_answers"), ("rpm_pe_kmh", "rpm_per_kmh"), ("treapta", "gear"),
    ("presiune_dpf_14F5_brut_neconfirmat", "dpf_pressure_14F5_raw_unconfirmed"),
    ("offset_dpf_14F5_brut_neconfirmat", "dpf_offset_14F5_raw_unconfirmed"),
    ("debit_aer_g_s", "air_flow_g_s"), ("presiune_rampa_bar", "rail_pressure_bar"), ("aer_exterior_C", "outside_air_C"),
    ("pedala_pct", "pedal_pct"), ("egr_cerut_pct", "egr_commanded_pct"), ("egr_masurat_pct", "egr_measured_pct"),
    ("aer_racit_1_C", "charge_air_1_C"), ("aer_racit_2_C", "charge_air_2_C"),
    ("ecu_regenerare_activa", "ecu_regen_active"), ("ecu_regenerare_tip", "ecu_regen_type"),
    ("ecu_regenerare_prag_pct", "ecu_regen_threshold_pct"), ("ecu_regenerare_interval_min", "ecu_regen_interval_min"),
    ("ecu_regenerare_interval_km", "ecu_regen_interval_km"), ("clapeta_ceruta_pct", "throttle_commanded_pct"),
    ("clapeta_pct", "throttle_pct"), ("timp_de_la_pornire_s", "time_since_start_s"),
    ("km_de_la_stergere_erori", "km_since_codes_cleared"), ("incalziri_de_la_stergere_erori", "warmups_since_codes_cleared"),
    ("km_cu_martor_aprins", "km_with_lamp_on"), ("lichid_racire_2_C", "coolant_2_C"),
    ("raspuns_01_69_hex", "answer_01_69_hex"), ("raspuns_01_77_hex", "answer_01_77_hex"), ("raspuns_01_8B_hex", "answer_01_8B_hex"),
    ("raspuns_01_34_hex", "answer_01_34_hex"), ("raspuns_01_4F_hex", "answer_01_4F_hex"), ("raspuns_01_67_hex", "answer_01_67_hex"),
    ("raspuns_01_35_hex", "answer_01_35_hex"), ("raspuns_01_24_hex", "answer_01_24_hex"),
    ("vechime_aer_s", "air_age_s"), ("vechime_lambda_s", "lambda_age_s"), ("vechime_sarcina_s", "load_age_s"),
    ("pagina_nr", "page_number"), ("trip_distanta_m", "trip_distance_m"), ("trip_motorina_g", "trip_fuel_g"),
    ("trip_metri_cu_motorina", "trip_metres_with_fuel"), ("consum_acum_g_s", "fuel_rate_g_s"), ("imagini_pe_s", "frames_per_s"),
    ("cutie", "gearbox"), ("ulei_bord_714_202F_C_neconfirmat", "cluster_oil_714_202F_C_unconfirmed"),
    ("cutie_7E1_3816_brut_neconfirmat", "gearbox_7E1_3816_raw_unconfirmed"), ("treapta_afisata", "gear_shown"),
    ("ambreiaj1_7E1_102B_brut_neconfirmat", "clutch1_7E1_102B_raw_unconfirmed"),
    ("ambreiaj2_7E1_102C_brut_neconfirmat", "clutch2_7E1_102C_raw_unconfirmed"),
    ("tip", "type"),                    # the log of events: date;time;uptime_s;type;text
]
SUFFIX = ("_neconfirmat", "_unconfirmed")   # added by the program to the columns that are not confirmed yet

# ---- Fixed words in the cells of a row --------------------------------------------------------
WORDS = [
    ("Date insuficiente", "Not enough data"), ("Atentie", "Attention"), ("Regenerare necesara", "Regeneration needed"),
    ("Regenerare probabila", "Regeneration probable"), ("Critic", "Critical"),
    ("fara_identificator", "no_identifier"), ("refuzat", "refused"), ("cere_sesiune", "needs_session"),
    ("fara_raspuns", "no_answer"), ("valoare_invalida", "invalid_value"),
    ("automata", "automatic"), ("manuala", "manual"),
]

# ---- The log of events (LOG/<date>_<time>_EV.CSV): the "type" column ----------------------------
EVENT_TYPES = [
    ("MASINA", "CAR"), ("MODUL", "MODULE"), ("SESIUNE", "SESSION"), ("ASCULTARE", "LISTEN"), ("CUTIE", "GEARBOX"),
    ("PAZA", "GUARD"), ("CONTOR", "COUNTER"), ("VERSIUNE", "VERSION"), ("MOD", "MODE"), ("CEAS", "CLOCK"),
]
SAME_TYPES = ("START", "DPF", "TRIP", "REGEN", "RTC", "CAN", "SD", "WIFI", "PC", "VCDS", "UDS")

# ---- The texts of the events, as the program writes them (%s, %u, %lu, %d, %.1f, %.0f as in printf) ---------
# Longer ones first where one text is the beginning of another.
TEXTS = [
    # the OBD client
    ("Sesiune: ", "Session: "), ("MODUL: ", "MODULE: "), ("OBD: masti", "OBD: masks"), ("=da", "=yes"), ("=nu", "=no"),
    ("fara raspuns la 10 03", "no answer to 10 03"),
    ("ECU-ul nu mai raspunde la cererile obisnuite", "the ECU no longer answers the usual requests"),
    ("ECU-ul nu mai raspunde", "the ECU no longer answers"), ("ECU-ul cere sesiunea din nou", "the ECU asks for the session again"),
    ("motorul este oprit", "the engine is stopped"), ("oprita din setari", "turned off in the settings"),
    ("alt tester pe magistrala", "another tester on the bus"), ("modul Ascultare", "Listening mode"),
    ("inchisa", "closed"), ("deschisa", "opened"), ("pierduta", "lost"), ("refuzata", "refused"),
    (" brut (1 hPa pe unitate, neconfirmat)", " raw (1 hPa per unit, unconfirmed)"), ("(imposibil)", "(impossible)"),
    ("raspuns lung, format necunoscut", "long answer, unknown format"), (" 49 02, 17 caractere", " 49 02, 17 characters"),
    ("format necunoscut", "unknown format"), ("fara raspuns", "no answer"),
    # the car, the gearbox, the mode
    (" (dupa liste)", " (from the lists)"), (" (cod spus de ECU)", " (code told by the ECU)"), (" (cod si liste)", " (code and lists)"),
    ("; fara limite: valorile raman albe", "; no limits: the values stay white"), ("; limite din ghid", "; limits from the guide"),
    ("; limite necunoscute: valorile raman albe", "; unknown limits: the values stay white"),
    ("motor %s, fara fisa", "engine %s, no sheet"), ("motor necunoscut", "unknown engine"),
    (", manuala", ", manual"), (", automata", ", automatic"),
    ("treapta din 7E1 22 3816 se potriveste cu cea calculata: treapta = octet - %u; de acum se arata ea",
     "the gear from 7E1 22 3816 matches the calculated one: gear = byte - %u; from now on it is shown"),
    ("se asteapta ECU-ul", "waiting for the ECU"), ("ECU-ul nu raspunde: ultimele valori", "the ECU does not answer: last values"),
    ("ECU-ul raspunde", "the ECU answers"), ("Demo pornit din Setari", "Demo started from Settings"), ("Ascultare", "Listening"),
    ("pornita: placa nu transmite nimic", "on: the board sends nothing"), ("oprita: mod normal", "off: normal mode"),
    # DPF, regenerations, trips
    ("offset 22 14F5 cu motorul oprit: %d hPa (neconfirmat), apa %s C, oprit de %lu s",
     "offset 22 14F5 with the engine stopped: %d hPa (unconfirmed), coolant %s C, stopped for %lu s"),
    ("regenerare in curs", "regeneration running"), ("fara regenerare", "no regeneration"),
    ("a inceput; funingine masurata %s", "started; measured soot %s"),
    ("%s; durata %s, distanta %.1f km, funingine masurata %s, maxim %s", "%s; duration %s, distance %.1f km, measured soot %s, maximum %s"),
    ("%s; contor de la regenerare %s km, funingine calculata %s g, masurata %s g",
     "%s; counter since regeneration %s km, calculated soot %s g, measured %s g"),
    ("pornire motor", "engine start"), ("sfarsit de regenerare", "end of regeneration"), ("contorul a scazut", "the counter dropped"),
    ("funinginea calculata a scazut", "the calculated soot dropped"),
    ("%s terminat; inceput %s, distanta %.1f km, durata %s, medie %.0f km/h, consum estimat %s l/100 km",
     "%s ended; started %s, distance %.1f km, duration %s, average %.0f km/h, estimated consumption %s l/100 km"),
    ("Acum", "Now"), ("istoric golit din pagina Card", "history cleared from the Card page"),
    # the board itself
    ("repornire %u din %u: %s", "restart %u of %u: %s"), ("versiunea noua merge si este pastrata", "the new version works and is kept"),
    ("placa sau ecranul nu a pornit", "the board or the screen did not start"), ("interfata nu a pornit", "the interface did not start"),
    ("pornirea nu s-a terminat", "the start did not finish"), ("nu s-a desenat nimic", "nothing was drawn"),
    ("ecranul s-a blocat", "the screen stopped"), ("citirea ECU-ului s-a blocat", "the reading of the ECU stopped"),
    ("CAN-ul nu a pornit", "CAN did not start"), ("bus-off: %lu de la pornire", "bus-off: %lu since start"),
    ("RTC oprit: ora citita din ceasul placii nu avanseaza", "RTC stopped: the time read from the clock of the board does not advance"),
    ("RTC oprit: ora citita din PCF85063 nu avanseaza; setati ora si verificati bateria",
     "RTC stopped: the time read from the PCF85063 does not advance; set the time and check the battery"),
    ("ora de pe internet nu a putut fi scrisa in ceasul placii", "the time from the internet could not be written to the clock of the board"),
    ("ora potrivita de pe internet", "time set from the internet"),
    # the card and the network
    ("sterse de utilizator: %lu fisiere (%s)", "deleted by the user: %lu files (%s)"),
    ("curatare jurnal: %lu fisiere vechi sterse", "log cleanup: %lu old files deleted"),
    ("capturi CAN", "CAN captures"), ("jurnale", "logs"), ("poze", "pictures"),
    ("un PC a fost legat de placa", "a PC was paired with the board"), ("legatura s-a oprit", "the link stopped"),
    ("parola nu a fost primita de retea", "the network did not accept the password"), ("radioul nu a pornit", "the radio did not start"),
    ("conectat", "connected"), ("oprit", "off"),
]
# Texts of versions older than V13.6, which were never published; convert.py knows them too.
OLDER_TEXTS = [
    ("DEMO: ECU-ul nu raspunde de %u s", "DEMO: the ECU has not answered for %u s"), ("Ascultare: DEMO oprit", "Listening: DEMO off"),
    ("CAN: ECU-ul raspunde", "CAN: the ECU answers"), (" brut, scara necunoscuta", " raw, unknown scale"),
    ("Funinginea masurata difera cu peste %u g de cea calculata", "The measured soot differs by more than %u g from the calculated one"),
]
# Also in English from V13.10 on, taken from the texts of the screen instead of their Romanian translation: the reason of
# the DPF verdict (the column dpf_reason and the DPF events), how a regeneration ended, durations ("2 days 3 h") and the
# page in the name of a picture (SHOT/Mainpage_<date>_<time>.bmp instead of SHOT/Paginaprinc_...).

_SPEC = re.compile(r"%(?:\.\d)?(?:lu|u|d|s|f)")


def _pattern(old):
    """A printf text as a regular expression, one group for each %."""
    parts = _SPEC.split(old)
    kinds = _SPEC.findall(old)
    groups = ["(.+?)" if k == "%s" else r"(-?\d+(?:\.\d+)?)" for k in kinds]
    if kinds and kinds[-1] == "%s" and not parts[-1]:
        groups[-1] = "(.+)"  # a text at the very end runs to the end of the line
    return "".join(re.escape(p) + (groups[i] if i < len(groups) else "") for i, p in enumerate(parts))


_TEXT_RULES = [(re.compile(_pattern(old)), _SPEC.split(new), [k == "%s" for k in _SPEC.findall(old)])
               for old, new in sorted(TEXTS + OLDER_TEXTS, key=lambda t: -len(t[0]))]
_COLUMN = dict(COLUMNS)
_WORD = dict(WORDS)
_TYPE = dict(EVENT_TYPES)


def column(name):
    """The English name of a column of the log of values or of events."""
    if name in _COLUMN:
        return _COLUMN[name]
    if name.endswith(SUFFIX[0]) and name[:-len(SUFFIX[0])] in _COLUMN:
        return _COLUMN[name[:-len(SUFFIX[0])]] + SUFFIX[1]
    return name


def text(old):
    """An event text or a line of the OBD client, in English: the longest text first, and what a %s holds too."""
    marks = []

    def keep(parts, words):
        def put(match):
            groups = [text(g) if words[i] else g for i, g in enumerate(match.groups())]
            marks.append("".join(p + (groups[i] if i < len(groups) else "") for i, p in enumerate(parts)))
            return "\x00%d\x00" % (len(marks) - 1)
        return put
    for rule, parts, words in _TEXT_RULES:
        old = rule.sub(keep(parts, words), old)
    while "\x00" in old:
        old = re.sub("\x00(\\d+)\x00", lambda m: marks[int(m.group(1))], old)
    return old


def cell(old):
    """A cell of a row: a fixed word, a list of column names, or left as it is."""
    if old in _WORD:
        return _WORD[old]
    parts = re.split(r"([ ,=:]+)", old)
    if len(parts) > 1 or old in _COLUMN or old.endswith(SUFFIX[0]):
        return "".join(_WORD.get(p, column(p)) for p in parts)
    return old


def event_type(old):
    return _TYPE.get(old, old)


def markdown(first="Up to V13.9", second="From V13.10 on", titles=("Columns", "Words in the cells", "Types of events", "Texts of the events")):
    def table(title, rows):
        return "### %s\n\n| %s | %s |\n| --- | --- |\n%s\n" % (title, first, second, "\n".join("| `%s` | `%s` |" % r for r in rows))
    rows = [COLUMNS + [("..." + SUFFIX[0], "..." + SUFFIX[1])], WORDS, EVENT_TYPES, TEXTS]
    return "\n".join(table(title, part) for title, part in zip(titles, rows))


if __name__ == "__main__":
    import sys
    if sys.argv[1:] == ["pairs"]:
        for old, new in sorted(TEXTS, key=lambda t: -len(t[0])):
            if "%" not in old:
                print(old + "\t" + new)
    else:
        print(markdown())
