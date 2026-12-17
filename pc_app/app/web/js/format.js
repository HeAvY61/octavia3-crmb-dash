// Numbers and times: decimal comma in Romanian, point in English.
import {language} from "./i18n.js";

export const number = (x, decimals) => Number(x).toLocaleString(language() === "ro" ? "ro-RO" : "en-GB",
  {minimumFractionDigits: decimals, maximumFractionDigits: decimals, useGrouping: false});

export const clock = seconds => new Date(seconds * 1000).toISOString().slice(11, 19);

export const duration = s => s < 3600 ? `${Math.floor(s / 60)} min ${Math.floor(s % 60)} s`
  : `${Math.floor(s / 3600)} h ${Math.floor(s % 3600 / 60)} min`;
