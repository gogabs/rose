//! Números por extenso em português do Brasil.

use crate::util::sb_word;

const U: [&str; 20] = [
    "zero", "um", "dois", "três", "quatro", "cinco", "seis", "sete", "oito", "nove", "dez", "onze", "doze", "treze",
    "catorze", "quinze", "dezesseis", "dezessete", "dezoito", "dezenove",
];
const T: [&str; 10] = ["", "", "vinte", "trinta", "quarenta", "cinquenta", "sessenta", "setenta", "oitenta", "noventa"];
const H: [&str; 10] = [
    "", "cento", "duzentos", "trezentos", "quatrocentos", "quinhentos", "seiscentos", "setecentos", "oitocentos",
    "novecentos",
];
const HF: [&str; 10] = [
    "", "cento", "duzentas", "trezentas", "quatrocentas", "quinhentas", "seiscentas", "setecentas", "oitocentas",
    "novecentas",
];

fn w(o: &mut Vec<u8>, s: &str) {
    sb_word(o, s.as_bytes());
}

fn unit(u: usize, fem: bool, o: &mut Vec<u8>) {
    if fem && u == 1 {
        w(o, "uma");
    } else if fem && u == 2 {
        w(o, "duas");
    } else {
        w(o, U[u]);
    }
}

fn group(g: usize, fem: bool, o: &mut Vec<u8>) {
    if g == 100 {
        w(o, "cem");
        return;
    }
    let h = g / 100;
    let r = g % 100;
    if h != 0 {
        w(o, if fem { HF[h] } else { H[h] });
        if r != 0 {
            w(o, "e");
        }
    }
    if r != 0 {
        if r < 20 {
            unit(r, fem, o);
        } else {
            w(o, T[r / 10]);
            if r % 10 != 0 {
                w(o, "e");
                unit(r % 10, fem, o);
            }
        }
    }
}

pub fn num_cardinal(n: u64, fem: bool, o: &mut Vec<u8>) {
    const S1: [&str; 7] = ["", "mil", "milhão", "bilhão", "trilhão", "quatrilhão", "quintilhão"];
    const SP: [&str; 7] = ["", "mil", "milhões", "bilhões", "trilhões", "quatrilhões", "quintilhões"];
    if n == 0 {
        w(o, "zero");
        return;
    }
    let mut g = [0usize; 7];
    let mut ng = 0;
    let mut n = n;
    while n != 0 && ng < 7 {
        g[ng] = (n % 1000) as usize;
        ng += 1;
        n /= 1000;
    }
    let mut low = 0;
    while low < ng && g[low] == 0 {
        low += 1;
    }
    for k in (0..ng).rev() {
        if g[k] == 0 {
            continue;
        }
        /* "mil e cem", "dois mil e cinco", mas "mil duzentos e trinta" */
        if k < ng - 1 && k == low && (g[k] < 100 || g[k] % 100 == 0) {
            w(o, "e");
        }
        if k == 1 && g[k] == 1 {
            w(o, "mil");
            continue;
        }
        group(g[k], if k <= 1 { fem } else { false }, o);
        if k >= 1 {
            w(o, if g[k] == 1 { S1[k] } else { SP[k] });
        }
    }
}

const OU: [&str; 10] = ["", "primeiro", "segundo", "terceiro", "quarto", "quinto", "sexto", "sétimo", "oitavo", "nono"];
const OT: [&str; 10] = [
    "", "décimo", "vigésimo", "trigésimo", "quadragésimo", "quinquagésimo", "sexagésimo", "septuagésimo", "octogésimo",
    "nonagésimo",
];
const OH: [&str; 10] = [
    "", "centésimo", "ducentésimo", "trecentésimo", "quadringentésimo", "quingentésimo", "sexcentésimo",
    "septingentésimo", "octingentésimo", "noningentésimo",
];

pub fn num_ordinal(n: u32, fem: bool, o: &mut Vec<u8>) {
    if n == 0 || n > 999 {
        num_cardinal(n as u64, fem, o);
        return;
    }
    let n = n as usize;
    let mut ws: Vec<&str> = Vec::new();
    if n / 100 != 0 {
        ws.push(OH[n / 100]);
    }
    if (n / 10) % 10 != 0 {
        ws.push(OT[(n / 10) % 10]);
    }
    if n % 10 != 0 {
        ws.push(OU[n % 10]);
    }
    for x in ws {
        let mut t = x.as_bytes().to_vec();
        t.truncate(63);
        if fem && !t.is_empty() && *t.last().unwrap() == b'o' {
            *t.last_mut().unwrap() = b'a';
        }
        sb_word(o, &t);
    }
}
