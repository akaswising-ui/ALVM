room JumpFix {
    void conditionalReturn(boolean exitEarly) {
        if (exitEarly) {
            return;
        }
        AL.print("continued");
    }

    public static void main() {
        conditionalReturn(false);
        conditionalReturn(true);

        int level = 2;
        if (level == 1) {
            AL.print("one");
        } else if (level == 2) {
            AL.print("two");
        } else {
            AL.print("other");
        }

        double diagonal = AL.Math.hypot(3.0, 4.0);
        double midpoint = AL.Math.lerp(10.0, 20.0, 0.25);
        AL.print(diagonal);
        AL.print(midpoint);
    }
}
