package spectate.mobile;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

final class CardTextParser {
    static final class Line {
        final String text;
        final int left;
        final int top;
        final int height;

        Line(String text, int left, int top, int height) {
            this.text = text.replaceAll("[\\p{Cc}<>]", " ").trim();
            this.left = left;
            this.top = top;
            this.height = height;
        }
    }

    static final class Details {
        final String name;
        final String text;
        final int health;

        Details(String name, String text, int health) {
            this.name = name;
            this.text = text;
            this.health = health;
        }
    }

    private static final Pattern HEALTH = Pattern.compile(
            "(?:最大生命值|生命值|血量|(?:max\\s+)?health)\\s*[:：]?\\s*([0-9][0-9,]{0,7})(?![0-9,])",
            Pattern.CASE_INSENSITIVE);
    private static final Pattern TAG = Pattern.compile(
            "^(?:小型|中型|大型|小|中|大|物品|怪物|技能|附魔|普通|青铜|白银|黄金|钻石|传奇)(?:[ /、·|]+(?:小型|中型|大型|物品|怪物|技能|附魔|普通|青铜|白银|黄金|钻石|传奇))*$");

    private CardTextParser() {}

    static Details parse(List<Line> input, int height) {
        if (input.isEmpty() || height <= 0) return null;
        List<Line> lines = new ArrayList<>(input);
        lines.sort(Comparator.comparingInt((Line line) -> line.top).thenComparingInt(line -> line.left));
        int largest = 0;
        for (Line line : lines)
            if (titleCandidate(line, height)) largest = Math.max(largest, line.height);

        Line title = null;
        for (Line line : lines) {
            if (titleCandidate(line, height) && line.height * 4 >= largest * 3) {
                title = line;
                break;
            }
        }
        if (title == null) return null;
        List<String> body = new ArrayList<>();
        int health = 0;
        for (Line line : lines) {
            if (line.top <= title.top || line.text.isEmpty() || line.text.equals(title.text)
                    || body.contains(line.text)) continue;
            body.add(line.text);
            if (health == 0) {
                Matcher value = HEALTH.matcher(line.text);
                if (value.find()) {
                    try { health = Integer.parseInt(value.group(1).replace(",", "")); }
                    catch (NumberFormatException ignored) {}
                }
            }
            if (body.size() == 10) break;
        }
        return new Details(title.text, String.join("\n", body), health);
    }

    private static boolean titleCandidate(Line line, int height) {
        if (line.top > height * .45 || line.height < 7 || line.text.length() < 2
                || line.text.length() > 48 || TAG.matcher(line.text).matches()
                || HEALTH.matcher(line.text).find()) return false;
        if (line.text.matches("^(?:造成|获得|治疗|每当|当你|如果|使用|对敌|Deal |Gain |Heal |When |If ).*")
                || line.text.matches(".*[。！？!?：:].*")) return false;
        int letters = 0;
        for (int i = 0; i < line.text.length(); ++i)
            if (Character.isLetter(line.text.charAt(i))) ++letters;
        return letters >= 2;
    }
}
