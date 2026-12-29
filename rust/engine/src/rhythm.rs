//! Rythmes euclidiens (Bjorklund).

pub type Pattern = [i32; 32];

fn build(level: i32, counts: &[i32; 32], remainders: &[i32; 33], output: &mut Vec<i32>) {
    match level {
        -1 => output.push(0),
        -2 => output.push(1),
        _ => {
            for _ in 0..counts[level as usize] {
                build(level - 1, counts, remainders, output);
            }
            if remainders[level as usize] != 0 {
                build(level - 2, counts, remainders, output);
            }
        }
    }
}

pub fn euclidean(steps: i32, pulses: i32, rotation: i32) -> Pattern {
    let mut result = [0; 32];
    let steps = steps.clamp(1, 32);
    let pulses = pulses.clamp(0, steps);
    if pulses == 0 {
        return result;
    }
    if pulses == steps {
        result[..steps as usize].fill(1);
        return result;
    }

    let mut counts = [0; 32];
    let mut remainders = [0; 33];
    remainders[0] = pulses;
    let mut divisor = steps - pulses;
    let mut level = 0;
    loop {
        counts[level] = divisor / remainders[level];
        remainders[level + 1] = divisor % remainders[level];
        divisor = remainders[level];
        level += 1;
        if remainders[level] <= 1 {
            break;
        }
    }
    counts[level] = divisor;

    let mut raw = Vec::with_capacity(32);
    build(level as i32, &counts, &remainders, &mut raw);
    let first = raw.iter().position(|&pulse| pulse != 0).unwrap_or(0) as i32;
    let rotation = rotation.rem_euclid(steps);
    for i in 0..steps {
        result[i as usize] = raw[((first + i + rotation) % steps) as usize];
    }
    result
}
