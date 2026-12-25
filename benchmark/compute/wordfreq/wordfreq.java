// wordfreq: a text of 300,000 words (5,000 different made-up words, some far more frequent than others) is split
// at its spaces and the words are counted in a map from text to number, 20 times a round with a new map each time;
// then every word of the vocabulary is looked up.
// The result adds up, per count, the sum of count * (index mod 97 + 1) over the vocabulary and the number of
// different words * 1000003.
import java.util.HashMap;

public class wordfreq {
    static final int VOCABULARY = 5000;
    static final int WORDS = 300000;
    static final int COUNTS = 20;

    static long seed = 74755;

    static long nextRandom() {
        seed = ((seed * 1309) + 13849) & 65535;
        return seed;
    }

    static long countWords(String text, String[] vocabulary) {
        HashMap<String, Integer> counts = new HashMap<>();
        int length = text.length();
        int start = 0;
        for (int i = 0; i <= length; i++) {
            if (i == length || text.charAt(i) == ' ') {
                String word = text.substring(start, i);
                counts.put(word, counts.getOrDefault(word, 0) + 1);
                start = i + 1;
            }
        }
        long total = 0;
        for (int i = 0; i < VOCABULARY; i++) {
            total += (long) counts.getOrDefault(vocabulary[i], 0) * (i % 97 + 1);
        }
        total += (long) counts.size() * 1000003;
        return total;
    }

    static long oneRound(String text, String[] vocabulary) {
        long total = 0;
        for (int n = 0; n < COUNTS; n++) total += countWords(text, vocabulary);
        return total;
    }

    static String[] makeVocabulary() {
        String[] vocabulary = new String[VOCABULARY];
        for (int i = 0; i < VOCABULARY; i++) {
            long letters = 3 + (nextRandom() >> 8) % 8;
            StringBuilder word = new StringBuilder();
            for (long k = 0; k < letters; k++) word.append((char) ('a' + nextRandom() % 26));
            vocabulary[i] = word.toString();
        }
        return vocabulary;
    }

    static String makeText(String[] vocabulary) {
        StringBuilder text = new StringBuilder();
        for (int i = 0; i < WORDS; i++) {
            long r = nextRandom();
            String word = vocabulary[(int) ((r * r) / 65536 % VOCABULARY)];
            if (i > 0) text.append(' ');
            text.append(word);
        }
        return text.toString();
    }

    public static void main(String[] args) {
        int rounds = args.length > 0 ? Integer.parseInt(args[0]) : 1;
        String[] vocabulary = makeVocabulary();
        String text = makeText(vocabulary);
        long result = 0;
        for (int r = 1; r <= rounds; r++) {
            long started = System.nanoTime();
            result = oneRound(text, vocabulary);
            System.out.println("round " + r + ": " + (System.nanoTime() - started) / 1000);
        }
        System.out.println("result: " + result);
    }
}
